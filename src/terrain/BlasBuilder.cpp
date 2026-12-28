//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "BlasBuilder.hpp"

#include <vulkan-helper/engine/executor/ScopedNewCommandBufferExecutor.hpp>
#include <vulkan-helper/engine/executor/ScopedPipelineBarrierRecorder.hpp>
#include "TerrainLayout.hpp"

namespace merutilm::biome {

    BlasBuilder::BlasBuilder(vkh::Core &core, vkh::CommandPool &commandPool) : core(core), commandPool(commandPool) {
        compaction = std::make_unique<vkh::AccelerationStructureCompactionQuery>(core, Constants::BATCH_CHUNKS);
    }

    BlasBuilder::~BlasBuilder() {
        if (scratch.buffer != VK_NULL_HANDLE) vkh::BufferContext::destroyContext(core, scratch);
    }

    std::vector<vkh::AccelerationStructureContext> BlasBuilder::build(const std::span<const vkh::TriangleGeometry> allGeometries) {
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
                scratchOffsets[i] = scratchTotal;
                scratchTotal += vkh::AccelerationStructureUtils::alignScratch(core, sizes.buildScratchSize);
            }
            const VkDeviceSize alignment = vkh::AccelerationStructureUtils::alignScratch(core, 1);
            if (scratch.buffer == VK_NULL_HANDLE || scratch.bufferSize < scratchTotal + alignment) {
                if (scratch.buffer != VK_NULL_HANDLE) {
                    vkh::BufferContext::destroyContext(core, scratch);
                }
                scratch = createScratch(core, scratchTotal * 5 / 4); // headroom: fewer reallocations
            }
            const VkDeviceAddress scratchBase = scratchAddress(core, scratch);

            // build + compacted sizes
            std::vector<VkAccelerationStructureKHR> handles(geometries.size());
            {
                const vkh::ScopedNewCommandBufferExecutor executor(core, commandPool);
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
                const vkh::ScopedNewCommandBufferExecutor executor(core, commandPool);
                const VkCommandBuffer cbh = executor.getCommandBuffer().getCommandBufferHandle();
                for (size_t i = 0; i < geometries.size(); ++i) {
                    compacted[i] = vkh::AccelerationStructureContext::createContext(
                            core, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, compactSizes[i]);
                    vkh::AccelerationStructureUtils::cmdCopyCompacted(core, cbh, result[i], compacted[i]);
                }
            }
            for (size_t i = 0; i < geometries.size(); ++i) {
                vkh::AccelerationStructureContext::destroyContext(core, result[i]); // the copy has completed
            }
            all.insert(all.end(), compacted.begin(), compacted.end());
        }
        return all;
    }

    vkh::BufferContext BlasBuilder::createScratch(vkh::Core &core, const VkDeviceSize size) {
        const VkDeviceSize alignment = vkh::AccelerationStructureUtils::alignScratch(core, 1);
        return vkh::BufferContext::createContext(
                core, {.size = vkh::AccelerationStructureUtils::alignScratch(core, size) + alignment,
                       .usage = vkh::AccelerationStructureUtils::SCRATCH_USAGE,
                       .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});
    }

    VkDeviceAddress BlasBuilder::scratchAddress(vkh::Core &core, const vkh::BufferContext &scratch) {
        return vkh::AccelerationStructureUtils::alignScratch(core, vkh::BufferContext::getDeviceAddress(core, scratch));
    }
} // namespace merutilm::biome
