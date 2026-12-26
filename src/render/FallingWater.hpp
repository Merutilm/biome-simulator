//
// Created by Claude Opus 5.6 on 2026-12-27.
//

#pragma once
#include <glm/glm.hpp>
#include <vector>
#include <vulkan-helper/engine/Engine.hpp>
#include <vulkan-helper/engine/context/BufferContext.hpp>

namespace vkh = merutilm::vkh;

namespace merutilm::biome {

    /**
     * The waterfalls around the camera and the places where the sea breaks on a cliff, in a buffer for the shaders that
     * draw them (falling_water.glsl). Searched anew after the camera moved on.
     * Created before the scene pipelines (their descriptors read it).
     */
    class FallingWater {
    public:
        static constexpr uint32_t MAX_PLACES = 24;

        // the frames in flight still read the lists before the newest one
        static constexpr uint32_t LISTS = 4;

        /** FallingPlace in falling_water.glsl. */
        struct Place {
            // x, upper water level, z of the middle of the lip; w: half the width (m)
            glm::vec4 lip;

            // xy: horizontal, into the rock; z: lower water level; w: 0 waterfall, 1 surf
            glm::vec4 direction;
        };

    private:
        /** One list: the first element is the header. */
        static constexpr uint32_t STRIDE = MAX_PLACES + 1;
        vkh::Core &core;
        vkh::BufferContext buffer{};
        uint32_t list = 0;
        uint32_t falls = 0;
        uint32_t surf = 0;
        bool searched = false;
        uint32_t searchedSeed = 0;
        glm::vec2 searchedAt = {};
        static FallingWater *current;

    public:
        explicit FallingWater(vkh::Engine &engine);

        ~FallingWater();

        FallingWater(const FallingWater &) = delete;
        FallingWater &operator=(const FallingWater &) = delete;
        FallingWater(FallingWater &&) = delete;
        FallingWater &operator=(FallingWater &&) = delete;

        [[nodiscard]] const vkh::BufferContext &getBuffer() const { return buffer; }

        /** Index of the first place of the newest list in the buffer. */
        [[nodiscard]] uint32_t getFirst() const { return list * STRIDE + 1; }

        /** The waterfalls come first, the places with surf behind them. */
        [[nodiscard]] uint32_t getFalls() const { return falls; }

        [[nodiscard]] uint32_t getSurf() const { return surf; }

        /** The newest list, for the shaders that get it with their instance. */
        [[nodiscard]] uint32_t getList() const { return list; }

        /** Before the draws of a frame are recorded. */
        void update(uint32_t seed, glm::vec2 camera);

        static FallingWater &get();

    private:
        /** Points on the walls of the cliffs that stand in the sea, near the camera. */
        static std::vector<Place> findSurf(uint32_t seed, glm::vec2 camera);
    };
} // namespace merutilm::biome
