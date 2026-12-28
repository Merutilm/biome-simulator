//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#include "TerrainAccel.hpp"

#include <vulkan-helper/engine/executor/ScopedPipelineBarrierRecorder.hpp>

namespace merutilm::biome {

    TerrainAccel::TerrainAccel(vkh::Engine &engine) : engine(engine) {
        vkh::Core &core = engine.getCore();
        const VkAccelerationStructureBuildSizesInfoKHR sizes =
                vkh::AccelerationStructureUtils::getTlasBuildSizes(core, Constants::MAX_TLAS_INSTANCES, TLAS_FLAGS);
        for (uint32_t i = 0; i < vkh::Constants::MAX_FRAMES_IN_FLIGHT; ++i) {
            tlas[i] = vkh::AccelerationStructureContext::createContext(core, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR,
                                                                       sizes.accelerationStructureSize);
            tlasScratch[i] = BlasBuilder::createScratch(core, sizes.buildScratchSize);
            instanceBuffers[i] = vkh::BufferContext::createContext(
                    core, {.size = sizeof(VkAccelerationStructureInstanceKHR) * Constants::MAX_TLAS_INSTANCES,
                           .usage = vkh::AccelerationStructureUtils::GEOMETRY_INPUT_USAGE,
                           .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT});
            vkh::BufferContext::mapMemory(core, instanceBuffers[i]);
        }
    }

    TerrainAccel::~TerrainAccel() {
        vkh::Core &core = engine.getCore();
        core.getLogicalDevice().waitDeviceIdle();
        for (uint32_t i = 0; i < vkh::Constants::MAX_FRAMES_IN_FLIGHT; ++i) {
            vkh::AccelerationStructureContext::destroyContext(core, tlas[i]);
            vkh::BufferContext::destroyContext(core, tlasScratch[i]);
            vkh::BufferContext::destroyContext(core, instanceBuffers[i]);
        }
    }

    VkAccelerationStructureInstanceKHR *TerrainAccel::instances(const uint32_t frameIndex) const {
        return reinterpret_cast<VkAccelerationStructureInstanceKHR *>(instanceBuffers[frameIndex].mappedMemory);
    }

    void TerrainAccel::cmdBuildTlas(const VkCommandBuffer cbh, const uint32_t frameIndex,
                                    const uint32_t instanceCount) const {
        vkh::Core &core = engine.getCore();
        {
            // the meshes came from the background queue: their fences have made the writes available, this makes them visible
            vkh::ScopedPipelineBarrierRecorder barrier(cbh);
            barrier.cmdMemoryBarrier(0, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_INDEX_READ_BIT | VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR,
                                     VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                     VK_PIPELINE_STAGE_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT |
                                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT |
                                             VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR);
        }
        {
            // BLAS built / compacted in earlier submissions (queue order does not make their writes visible)
            vkh::ScopedPipelineBarrierRecorder barrier(cbh);
            barrier.cmdMemoryBarrier(VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR | VK_ACCESS_TRANSFER_WRITE_BIT,
                                     VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR |
                                             VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
                                     VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR |
                                             VK_PIPELINE_STAGE_TRANSFER_BIT,
                                     VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR);
        }
        vkh::AccelerationStructureUtils::cmdBuildTlas(core, cbh,
                                                      vkh::BufferContext::getDeviceAddress(core, instanceBuffers[frameIndex]),
                                                      instanceCount, TLAS_FLAGS, tlas[frameIndex],
                                                      BlasBuilder::scratchAddress(core, tlasScratch[frameIndex]));
        {
            vkh::ScopedPipelineBarrierRecorder barrier(cbh);
            barrier.cmdMemoryBarrier(VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
                                     VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR,
                                     VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                                     VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT |
                                             VK_PIPELINE_STAGE_VERTEX_SHADER_BIT);
        }
    }

    std::vector<VkAccelerationStructureKHR> TerrainAccel::tlasHandles() const {
        std::vector<VkAccelerationStructureKHR> handles;
        for (const auto &t: tlas) handles.push_back(t.handle);
        return handles;
    }

    uint64_t TerrainAccel::getTlasBytes() const {
        uint64_t bytes = 0;
        for (uint32_t i = 0; i < vkh::Constants::MAX_FRAMES_IN_FLIGHT; ++i) {
            bytes += tlas[i].size() + tlasScratch[i].bufferSize + instanceBuffers[i].bufferSize;
        }
        return bytes;
    }
} // namespace merutilm::biome
