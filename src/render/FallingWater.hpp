//
// Created by Claude Opus 5.6 on 2026-12-27.
//

#pragma once
#include <future>
#include <glm/glm.hpp>
#include <span>
#include <vector>
#include <vulkan-helper/engine/Engine.hpp>
#include <vulkan-helper/engine/context/BufferContext.hpp>

namespace vkh = merutilm::vkh;

namespace merutilm::biome {

    /**
     * The waterfalls around the camera and the places where the sea breaks on a cliff, in a buffer for the shaders that
     * draw them (falling_water.glsl). Searched anew, in the background, after the camera moved on.
     * Created before the scene pipelines (their descriptors read it).
     */
    class FallingWater {
    public:
        static constexpr uint32_t MAX_PLACES = 48;
        static constexpr uint32_t MAX_FALLS = 16;

        // SnowFalls::MOST
        static constexpr uint32_t MAX_SNOW = 16;

        // rings of drinking animals, in water.frag
        static constexpr uint32_t MAX_RINGS = 8;

        // the frames in flight still read the lists before the newest one
        static constexpr uint32_t LISTS = 4;

        /** FallingPlace in falling_water.glsl. */
        struct Place {
            // x, upper water level, z of the middle of the lip; w: half the width (m)
            // snow: the bough, relative to the camera, and half its width
            // rings: their middle, relative to the camera, but y: level of the water; w: 0 .. 1 how strong
            glm::vec4 lip;

            // xy: horizontal, into the rock; z: lower water level; w: 1 surf, 0 waterfall, -1 .. 0 waterfall, frozen by that share
            // snow: xy: drift (m/s), z: ground below the bough (m, negative), w: 2 + its age (s)
            // rings: s since they began and since they ended, 0 .. 1 their own rhythm
            glm::vec4 direction;
        };

    private:
        /** Result of a search: the falls, then the surf. */
        struct Found {
            std::vector<Place> places = {};
            uint32_t falls = 0;
        };

        /** One list: the first element is the header, the snow from the boughs and the rings follow behind the places with water. */
        static constexpr uint32_t STRIDE = 1 + MAX_PLACES + MAX_SNOW + MAX_RINGS;
        vkh::Core &core;
        vkh::BufferContext buffer{};
        uint32_t list = 0;
        uint32_t snowFalls = 0;
        Found found = {};

        // up to 20 ms near cliffs: not on the thread of the frames
        std::future<Found> pending = {};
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
        [[nodiscard]] uint32_t getFalls() const { return found.falls; }

        [[nodiscard]] uint32_t getSurf() const { return static_cast<uint32_t>(found.places.size()) - found.falls; }

        /** Snow falling from boughs: from getFirst() + MAX_PLACES on. */
        [[nodiscard]] uint32_t getSnowFalls() const { return snowFalls; }

        /** The newest list, for the shaders that get it with their instance. */
        [[nodiscard]] uint32_t getList() const { return list; }

        /**
         * Writes the list of this frame, before its draws are recorded. sea: WeatherCycle::getSea, waves: Breakers::getClock, snow: what falls from
         * the boughs, rings: in the water
         */
        void update(uint32_t seed, glm::vec2 camera, float sea, float waves, std::span<const Place> snow, std::span<const Place> rings);

        static FallingWater &get();

    private:
        /** The nearest waterfalls and places with surf, from the farthest on. */
        static Found search(uint32_t seed, glm::vec2 camera);

        /** Points on the walls of the cliffs that stand in the sea, near the camera. */
        static std::vector<Place> findSurf(uint32_t seed, glm::vec2 camera);
    };
} // namespace merutilm::biome
