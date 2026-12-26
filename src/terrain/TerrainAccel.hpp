//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-26.
//

#pragma once
#include <array>
#include <span>
#include <vulkan-helper/engine/Engine.hpp>
#include <vulkan-helper/engine/accel/AccelerationStructure.hpp>
#include <vulkan-helper/util/Constants.hpp>
#include "TerrainLayout.hpp"

namespace merutilm::biome {

    /**
     * Ray tracing structures of the terrain.
     *   BLAS: one per meshed chunk, built from the shared vertex / uint16 index pools right after the chunk is
     *         extracted, then compacted (synchronous, like the rest of chunk generation for now).
     *   TLAS: one per frame in flight, rebuilt every frame from all resident chunks. Instances are translated relative
     *         to the camera's LOD-0 chunk origin, the same frame the raster pass uses, so rays need no large
     *         coordinates (fragment: origin = relPos + cameraFrac).
     */
    class TerrainAccel {
        vkh::Engine &engine;
        vkh::WindowContext &wc;

        std::array<vkh::AccelerationStructureContext, vkh::Constants::MAX_FRAMES_IN_FLIGHT> tlas = {};
        std::array<vkh::BufferContext, vkh::Constants::MAX_FRAMES_IN_FLIGHT> instanceBuffers = {};
        std::array<vkh::BufferContext, vkh::Constants::MAX_FRAMES_IN_FLIGHT> tlasScratch = {};
        vkh::BufferContext blasScratch = {};
        std::unique_ptr<vkh::AccelerationStructureCompactionQuery> compaction = nullptr;
        uint64_t blasBytes = 0;
        uint64_t blasBytesBeforeCompaction = 0;

        static constexpr VkBuildAccelerationStructureFlagsKHR BLAS_FLAGS =
                VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR |
                VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR;
        static constexpr VkBuildAccelerationStructureFlagsKHR TLAS_FLAGS =
                VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;

    public:
        struct BlasInput {
            uint32_t vertexOffset; // vertex pool
            uint32_t vertices;
            uint32_t triangleOffset; // index pool, in triangles
            uint32_t triangles;
        };

        explicit TerrainAccel(vkh::Engine &engine, vkh::WindowContext &wc);

        ~TerrainAccel();

        TerrainAccel(const TerrainAccel &) = delete;

        TerrainAccel &operator=(const TerrainAccel &) = delete;

        TerrainAccel(TerrainAccel &&) = delete;

        TerrainAccel &operator=(TerrainAccel &&) = delete;

        /**
         * Builds and compacts one BLAS per input. The pools must already hold the meshes (the caller's extract
         * submission has completed). Synchronous: two submissions with waits.
         */
        [[nodiscard]] std::vector<vkh::AccelerationStructureContext> buildBlas(std::span<const BlasInput> inputs,
                                                                               const vkh::BufferContext &vertexPool,
                                                                               const vkh::BufferContext &indexPool);

        /** Same, for arbitrary triangle geometries (vegetation meshes). Any count (compacted in groups). */
        [[nodiscard]] std::vector<vkh::AccelerationStructureContext> buildBlas(std::span<const vkh::TriangleGeometry> geometries);

        /** The caller made sure no frame in flight still references it. */
        void destroyBlas(vkh::AccelerationStructureContext &blas);

        /** Instance slice of this frame (host visible, MAX_TLAS_INSTANCES entries); free once the frame's fence passed. */
        [[nodiscard]] VkAccelerationStructureInstanceKHR *instances(uint32_t frameIndex) const;

        /** Records this frame's TLAS build over the first instanceCount instances, with the barriers around it. */
        void cmdBuildTlas(VkCommandBuffer cbh, uint32_t frameIndex, uint32_t instanceCount) const;

        [[nodiscard]] std::vector<VkAccelerationStructureKHR> tlasHandles() const;

        [[nodiscard]] uint64_t getBlasBytes() const { return blasBytes; }

        [[nodiscard]] uint64_t getTlasBytes() const;

    private:
        /**
         * Scratch buffer of at least size usable bytes from scratchAddress on. The allocator only guarantees the
         * alignment of a storage buffer (64 on NVIDIA), builds need minAccelerationStructureScratchOffsetAlignment
         * (128): the buffer has room for moving the start up.
         */
        [[nodiscard]] vkh::BufferContext createScratch(VkDeviceSize size) const;

        /** First aligned address in a buffer made by createScratch. */
        [[nodiscard]] VkDeviceAddress scratchAddress(const vkh::BufferContext &scratch) const;
    };
} // namespace merutilm::biome
