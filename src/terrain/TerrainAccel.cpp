//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-26.
//

#include "TerrainAccel.hpp"

#include <vulkan-helper/engine/executor/ScopedNewCommandBufferExecutor.hpp>
#include <vulkan-helper/engine/executor/ScopedPipelineBarrierRecorder.hpp>

namespace merutilm::biome {

    TerrainAccel::TerrainAccel(vkh::Engine &engine, vkh::WindowContext &wc) : engine(engine), wc(wc) {
        vkh::Core &core = engine.getCore();
        const VkAccelerationStructureBuildSizesInfoKHR sizes =
                vkh::AccelerationStructureUtils::getTlasBuildSizes(core, Constants::MAX_TLAS_INSTANCES, TLAS_FLAGS);
        for (uint32_t i = 0; i < vkh::Constants::MAX_FRAMES_IN_FLIGHT; ++i) {
            tlas[i] = vkh::AccelerationStructureContext::createContext(core, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR,
                                                                       sizes.accelerationStructureSize);
            tlasScratch[i] = createScratch(sizes.buildScratchSize);
            instanceBuffers[i] = vkh::BufferContext::createContext(
                    core, {.size = sizeof(VkAccelerationStructureInstanceKHR) * Constants::MAX_TLAS_INSTANCES,
                           .usage = vkh::AccelerationStructureUtils::GEOMETRY_INPUT_USAGE,
                           .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT});
            vkh::BufferContext::mapMemory(core, instanceBuffers[i]);
        }
        compaction = std::make_unique<vkh::AccelerationStructureCompactionQuery>(core, Constants::BATCH_CHUNKS);
    }

    TerrainAccel::~TerrainAccel() {
        vkh::Core &core = engine.getCore();
        core.getLogicalDevice().waitDeviceIdle();
        compaction.reset();
        for (uint32_t i = 0; i < vkh::Constants::MAX_FRAMES_IN_FLIGHT; ++i) {
            vkh::AccelerationStructureContext::destroyContext(core, tlas[i]);
            vkh::BufferContext::destroyContext(core, tlasScratch[i]);
            vkh::BufferContext::destroyContext(core, instanceBuffers[i]);
        }
        if (blasScratch.buffer != VK_NULL_HANDLE) {
            vkh::BufferContext::destroyContext(core, blasScratch);
        }
    }

    std::vector<vkh::AccelerationStructureContext> TerrainAccel::buildBlas(const std::span<const BlasInput> inputs,
                                                                           const vkh::BufferContext &vertexPool,
                                                                           const vkh::BufferContext &indexPool) {
        vkh::Core &core = engine.getCore();
        if (inputs.empty()) {
            return {};
        }
        const VkDeviceAddress vertexBase = vkh::BufferContext::getDeviceAddress(core, vertexPool);
        const VkDeviceAddress indexBase = vkh::BufferContext::getDeviceAddress(core, indexPool);
        std::vector<vkh::TriangleGeometry> geometries(inputs.size());
        for (size_t i = 0; i < inputs.size(); ++i) {
            const BlasInput &in = inputs[i];
            geometries[i] = {.vertexAddress = vertexBase + static_cast<VkDeviceAddress>(in.vertexOffset) * sizeof(PackedVertex),
                             .vertexStride = sizeof(PackedVertex),
                             .maxVertex = in.vertices - 1,
                             .vertexFormat = VK_FORMAT_R32G32B32_SFLOAT,
                             .indexAddress = indexBase + static_cast<VkDeviceAddress>(in.triangleOffset) * 3 * sizeof(uint16_t),
                             .indexType = VK_INDEX_TYPE_UINT16,
                             .primitiveCount = in.triangles,
                             .flags = VK_GEOMETRY_OPAQUE_BIT_KHR};
        }
        return buildBlas(geometries);
    }

    std::vector<vkh::AccelerationStructureContext> TerrainAccel::buildBlas(
            const std::span<const vkh::TriangleGeometry> allGeometries) {
        vkh::Core &core = engine.getCore();
        std::vector<vkh::AccelerationStructureContext> all;
        for (size_t groupStart = 0; groupStart < allGeometries.size(); groupStart += compaction->getCapacity()) {
            const std::span<const vkh::TriangleGeometry> geometries = allGeometries.subspan(
                    groupStart, std::min<size_t>(compaction->getCapacity(), allGeometries.size() - groupStart));
            std::vector<vkh::AccelerationStructureContext> result(geometries.size());

            // sizes, scratch layout
            std::vector<VkDeviceSize> scratchOffsets(geometries.size());
            VkDeviceSize scratchTotal = 0;
            for (size_t i = 0; i < geometries.size(); ++i) {
                const auto sizes = vkh::AccelerationStructureUtils::getBlasBuildSizes(core, geometries[i], BLAS_FLAGS);
                result[i] = vkh::AccelerationStructureContext::createContext(
                        core, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, sizes.accelerationStructureSize);
                blasBytesBeforeCompaction += result[i].size();
                scratchOffsets[i] = scratchTotal;
                scratchTotal += vkh::AccelerationStructureUtils::alignScratch(core, sizes.buildScratchSize);
            }
            const VkDeviceSize alignment = vkh::AccelerationStructureUtils::alignScratch(core, 1);
            if (blasScratch.buffer == VK_NULL_HANDLE || blasScratch.bufferSize < scratchTotal + alignment) {
                if (blasScratch.buffer != VK_NULL_HANDLE) {
                    vkh::BufferContext::destroyContext(core, blasScratch);
                }
                blasScratch = createScratch(scratchTotal * 5 / 4); // headroom: fewer reallocations
            }
            const VkDeviceAddress scratchBase = scratchAddress(blasScratch);

            // build + compacted sizes
            std::vector<VkAccelerationStructureKHR> handles(geometries.size());
            {
                const vkh::ScopedNewCommandBufferExecutor executor(core, wc.getCommandPool());
                const VkCommandBuffer cbh = executor.getCommandBuffer().getCommandBufferHandle();
                {
                    // the extract pass wrote the pools in an earlier submission
                    vkh::ScopedPipelineBarrierRecorder barrier(cbh);
                    barrier.cmdMemoryBarrier(VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                                             VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                             VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR);
                }
                for (size_t i = 0; i < geometries.size(); ++i) {
                    vkh::AccelerationStructureUtils::cmdBuildBlas(core, cbh, geometries[i], BLAS_FLAGS, result[i],
                                                                  scratchBase + scratchOffsets[i]);
                    handles[i] = result[i].handle;
                }
                {
                    vkh::ScopedPipelineBarrierRecorder barrier(cbh);
                    barrier.cmdMemoryBarrier(VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
                                             VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR,
                                             VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                                             VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR);
                }
                compaction->cmdReset(cbh, 0, static_cast<uint32_t>(handles.size()));
                compaction->cmdWrite(cbh, handles, 0);
            }
            const std::vector<VkDeviceSize> compactSizes = compaction->fetch(0, static_cast<uint32_t>(handles.size()));

            // compact copies
            std::vector<vkh::AccelerationStructureContext> compacted(geometries.size());
            {
                const vkh::ScopedNewCommandBufferExecutor executor(core, wc.getCommandPool());
                const VkCommandBuffer cbh = executor.getCommandBuffer().getCommandBufferHandle();
                for (size_t i = 0; i < geometries.size(); ++i) {
                    compacted[i] = vkh::AccelerationStructureContext::createContext(
                            core, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, compactSizes[i]);
                    vkh::AccelerationStructureUtils::cmdCopyCompacted(core, cbh, result[i], compacted[i]);
                }
            }
            for (size_t i = 0; i < geometries.size(); ++i) {
                vkh::AccelerationStructureContext::destroyContext(core, result[i]); // the copy has completed
                blasBytes += compacted[i].size();
            }
            all.insert(all.end(), compacted.begin(), compacted.end());
        }
        return all;
    }

    void TerrainAccel::destroyBlas(vkh::AccelerationStructureContext &blas) {
        if (blas.valid()) {
            blasBytes -= blas.size();
            vkh::AccelerationStructureContext::destroyContext(engine.getCore(), blas);
        }
    }

    VkAccelerationStructureInstanceKHR *TerrainAccel::instances(const uint32_t frameIndex) const {
        return reinterpret_cast<VkAccelerationStructureInstanceKHR *>(instanceBuffers[frameIndex].mappedMemory);
    }

    void TerrainAccel::cmdBuildTlas(const VkCommandBuffer cbh, const uint32_t frameIndex,
                                    const uint32_t instanceCount) const {
        vkh::Core &core = engine.getCore();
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
                                                      scratchAddress(tlasScratch[frameIndex]));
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

    vkh::BufferContext TerrainAccel::createScratch(const VkDeviceSize size) const {
        vkh::Core &core = engine.getCore();
        const VkDeviceSize alignment = vkh::AccelerationStructureUtils::alignScratch(core, 1);
        return vkh::BufferContext::createContext(
                core, {.size = vkh::AccelerationStructureUtils::alignScratch(core, size) + alignment,
                       .usage = vkh::AccelerationStructureUtils::SCRATCH_USAGE,
                       .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});
    }

    VkDeviceAddress TerrainAccel::scratchAddress(const vkh::BufferContext &scratch) const {
        vkh::Core &core = engine.getCore();
        return vkh::AccelerationStructureUtils::alignScratch(core, vkh::BufferContext::getDeviceAddress(core, scratch));
    }
} // namespace merutilm::biome
