//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <cstdint>
#include <glm/glm.hpp>
#include <vulkan-helper/engine/Engine.hpp>
#include <vulkan-helper/engine/context/BufferContext.hpp>

namespace vkh = merutilm::vkh;

namespace merutilm::biome {

    /**
     * Probe GI storage (lighting.glsl / gi_update.comp): a 48-byte header (per-cascade grid origins, parameters)
     * followed by 2 cascades x 32 x 16 x 32 probes of 64 bytes (SH L1 RGB + key). World-anchored, toroidally
     * addressed: the grid follows the camera by moving its origin, probes keep their data while they stay inside.
     * Created before the scene pipelines (their descriptors read it).
     */
    class GiVolume {
    public:
        static constexpr uint32_t DX = 32, DY = 16, DZ = 32;
        static constexpr int32_t CASCADES = 2;
        static constexpr int32_t SPACING[CASCADES] = {4, 32};
        static constexpr uint32_t PROBES = DX * DY * DZ * CASCADES;
        static constexpr uint32_t HEADER_BYTES = 48;
        static constexpr uint32_t PROBE_BYTES = 64;

        struct Header {
            glm::ivec4 origin[CASCADES];
            glm::vec4 params; // x enabled, y update counter, z probes per update, w updates averaged per probe
        };
        static_assert(sizeof(Header) == HEADER_BYTES);

    private:
        vkh::Core &core;
        vkh::BufferContext buffer{};
        uint32_t counter = 0;
        uint32_t warmup = 0;
        glm::vec3 settledSun = {0, 0, 0}; // follows the sun slowly: how far the averaged light lags behind
        static GiVolume *current;

    public:
        GiVolume(vkh::Engine &engine, vkh::WindowContext &wc);

        ~GiVolume();

        GiVolume(const GiVolume &) = delete;
        GiVolume &operator=(const GiVolume &) = delete;
        GiVolume(GiVolume &&) = delete;
        GiVolume &operator=(GiVolume &&) = delete;

        [[nodiscard]] const vkh::BufferContext &getBuffer() const { return buffer; }

        /** Full updates for the next `frames` frames (after a teleport / at startup). */
        void requestWarmup(const uint32_t frames) { warmup = std::max(warmup, frames); }

        /**
         * Records the header update for this frame (grid origins around the camera) with the barriers around it.
         * Returns the number of probes to update (dispatch size). sunDir: the averages are kept short while it moves
         * fast (hour slider, high time speed).
         */
        uint32_t cmdBeginFrame(VkCommandBuffer cbh, glm::ivec3 cameraChunk, glm::vec3 cameraFrac, glm::vec3 sunDir);

        static GiVolume &get();
    };
} // namespace merutilm::biome
