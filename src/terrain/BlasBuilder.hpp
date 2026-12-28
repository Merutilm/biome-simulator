//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <memory>
#include <span>
#include <vector>
#include <vulkan-helper/engine/accel/AccelerationStructure.hpp>
#include <vulkan-helper/engine/cmd/CommandPool.hpp>

namespace vkh = merutilm::vkh;

namespace merutilm::biome {

    /** Builds compacted BLAS on the queue of a command pool. One thread at a time. */
    class BlasBuilder {
        vkh::Core &core;
        vkh::CommandPool &commandPool;
        vkh::BufferContext scratch = {};
        std::unique_ptr<vkh::AccelerationStructureCompactionQuery> compaction = nullptr;

        static constexpr VkBuildAccelerationStructureFlagsKHR BLAS_FLAGS =
                VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR |
                VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR;

    public:
        BlasBuilder(vkh::Core &core, vkh::CommandPool &commandPool);

        /** The device no longer uses the scratch buffer: every build has been waited for. */
        ~BlasBuilder();

        BlasBuilder(const BlasBuilder &) = delete;

        BlasBuilder &operator=(const BlasBuilder &) = delete;

        BlasBuilder(BlasBuilder &&) = delete;

        BlasBuilder &operator=(BlasBuilder &&) = delete;

        /**
         * One BLAS per geometry, any count (compacted in groups). The submissions that wrote the meshes have completed.
         * Synchronous: two submissions with waits per group.
         */
        [[nodiscard]] std::vector<vkh::AccelerationStructureContext> build(std::span<const vkh::TriangleGeometry> allGeometries);

        /**
         * Scratch buffer of at least size usable bytes from scratchAddress on. The allocator only guarantees the
         * alignment of a storage buffer (64 on NVIDIA), builds need minAccelerationStructureScratchOffsetAlignment
         * (128): the buffer has room for moving the start up.
         */
        [[nodiscard]] static vkh::BufferContext createScratch(vkh::Core &core, VkDeviceSize size);

        /** First aligned address in a buffer made by createScratch. */
        [[nodiscard]] static VkDeviceAddress scratchAddress(vkh::Core &core, const vkh::BufferContext &scratch);
    };
} // namespace merutilm::biome
