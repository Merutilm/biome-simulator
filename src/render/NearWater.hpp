//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>
#include <vulkan-helper/engine/Engine.hpp>
#include <vulkan-helper/engine/context/BufferContext.hpp>
#include <vulkan-helper/engine/context/ImageContext.hpp>
#include <vulkan-helper/engine/manage/DescriptorManager.hpp>
#include "terrain/Breakers.hpp"
#include "terrain/Flood.hpp"
#include "vegetation/WaterStonePlacement.hpp"
#include "wildlife/SettledCells.hpp"

namespace vkh = merutilm::vkh;

namespace merutilm::biome {

    class CPCNearWater;
    struct ScenePush;

    /**
     * Traces of the water around the camera in a texture (near_water.glsl) that near_water.comp keeps up to date: rings and
     * wakes of whoever wades or swims, the water that runs around stones, and the sand that the waves of the sea wet and that dries again. World-anchored,
     * toroidally addressed. Nothing is computed away from the water. Created before the scene pipelines (their descriptors sample it).
     */
    class NearWater {
    public:
        // near_water.glsl, near_water.comp
        static constexpr uint32_t SIZE = 512;
        static constexpr uint32_t LAYERS = 4;
        static constexpr uint32_t MAX_TOUCHES = 32;
        static constexpr uint32_t MAX_STONES = 8;

        // vec4 of one frame: the touches, two for each stone
        static constexpr uint32_t SOURCES = MAX_TOUCHES + 2 * MAX_STONES;

    private:
        /** Something that moves the water. */
        struct Touch {
            glm::dvec2 at;
            float radius;

            // m/s downwards in its middle
            float strength;

            // s since something fell in: the water swings on there and sends out one ring after the other
            float age = 0;
        };

        /** The stones of one placement cell. */
        struct StoneCell {
            glm::ivec2 cell;
            std::vector<WaterStone> stones;

            // of each stone: m that the greatest flood rises over it
            std::vector<float> rises;
        };

        // the sand in bands, one per frame
        static constexpr uint32_t BANDS = 8;

        // places around the camera that are asked for the sea, one after the other
        static constexpr uint32_t PROBES = 24;

        vkh::Engine &engine;
        vkh::ImageContext image{};
        vkh::BufferContext sources{};
        std::vector<Touch> touches = {};
        std::vector<Touch> pushes = {};
        uint32_t stateLayer = 0;
        bool initialized = false;

        // s since the water was last moved
        float calmFor = 1e9f;
        bool rippling = false;
        float lastTime = 0;
        std::array<bool, PROBES> beach = {};
        uint32_t probe = 0;
        glm::dvec2 probedAt = {1e12, 1e12};
        uint32_t probedSeed = 0;

        // so far away that the cells of all stones within RIPPLE_REACH are known
        SettledCells<StoneCell> stoneCells = {PLANT_CELL, 70.0};
        bool sandy = false;
        uint32_t band = 0;

        // scene time at which each band was last computed
        std::array<float, BANDS> bandTimes = {};
        static NearWater *current;

    public:
        explicit NearWater(vkh::Engine &engine);

        ~NearWater();

        NearWater(const NearWater &) = delete;
        NearWater &operator=(const NearWater &) = delete;
        NearWater(NearWater &&) = delete;
        NearWater &operator=(NearWater &&) = delete;

        [[nodiscard]] const vkh::ImageContext &getImage() const { return image; }

        [[nodiscard]] const vkh::BufferContext &getSources() const { return sources; }

        /**
         * Something falls or steps into the water at a place of the world (x, z): rings run away from there. On dry ground nothing
         * happens. radius: m, strength: m/s, 0.3 a step
         */
        void touch(glm::dvec2 at, float radius, float strength);

        /** Something moves on through the water: the wake of it. For every frame, strength: m/s of this frame */
        void push(glm::dvec2 at, float radius, float strength);

        /** Records the work of this frame with the barriers around it. sea: WeatherCycle::getSea, breakers: of the same frame, field: FloodHistory::getField */
        void cmdUpdate(VkCommandBuffer cbh, uint32_t frameIndex, const ScenePush &scene, float sea, const Breakers &breakers, const calc::FloodField &field,
                       CPCNearWater &pass);

        /** NEAR_WATER_BINDING in the shaders. */
        void appendInput(vkh::DescriptorManager &manager, uint32_t binding, VkShaderStageFlags stages = VK_SHADER_STAGE_FRAGMENT_BIT) const;

        static NearWater &get();

    private:
        /** Whether waves of the sea may reach ground within some 60 m. */
        bool besideSea(uint32_t seed, glm::dvec2 camera);

        /** Writes the stones that stand in the water around the camera, the nearest ones; returns how many. flood: at the camera */
        uint32_t writeStones(uint32_t frameIndex, const ScenePush &scene, glm::dvec2 camera, double eye, float flood, uint32_t seed);

        /** Writes what moves the water in this frame and forgets what is over; returns how many. dt: s since the last frame */
        uint32_t writeTouches(uint32_t frameIndex, const ScenePush &scene, float dt);
    };
} // namespace merutilm::biome
