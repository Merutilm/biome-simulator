//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <array>
#include <vulkan-helper/engine/Engine.hpp>
#include <vulkan-helper/engine/accel/AccelerationStructure.hpp>
#include <vulkan-helper/util/Constants.hpp>
#include "BlasBuilder.hpp"
#include "TerrainLayout.hpp"

namespace merutilm::biome {

    /**
     * Top level of the ray tracing structures (the BLAS come from BlasBuilder).
     *   TLAS: one per frame in flight, rebuilt every frame from all resident chunks. Instances are translated relative
     *         to the camera's LOD-0 chunk origin, the same frame the raster pass uses, so rays need no large
     *         coordinates (fragment: origin = relPos + cameraFrac).
     */
    class TerrainAccel {
        vkh::Engine &engine;

        std::array<vkh::AccelerationStructureContext, vkh::Constants::MAX_FRAMES_IN_FLIGHT> tlas = {};
        std::array<vkh::BufferContext, vkh::Constants::MAX_FRAMES_IN_FLIGHT> instanceBuffers = {};
        std::array<vkh::BufferContext, vkh::Constants::MAX_FRAMES_IN_FLIGHT> tlasScratch = {};
        static constexpr VkBuildAccelerationStructureFlagsKHR TLAS_FLAGS =
                VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR;

    public:
        explicit TerrainAccel(vkh::Engine &engine);

        ~TerrainAccel();

        TerrainAccel(const TerrainAccel &) = delete;

        TerrainAccel &operator=(const TerrainAccel &) = delete;

        TerrainAccel(TerrainAccel &&) = delete;

        TerrainAccel &operator=(TerrainAccel &&) = delete;

        /** Instance slice of this frame (host visible, MAX_TLAS_INSTANCES entries); free once the frame's fence passed. */
        [[nodiscard]] VkAccelerationStructureInstanceKHR *instances(uint32_t frameIndex) const;

        /** Records this frame's TLAS build over the first instanceCount instances, with the barriers around it. */
        void cmdBuildTlas(VkCommandBuffer cbh, uint32_t frameIndex, uint32_t instanceCount) const;

        [[nodiscard]] std::vector<VkAccelerationStructureKHR> tlasHandles() const;

        [[nodiscard]] uint64_t getTlasBytes() const;
    };
} // namespace merutilm::biome
