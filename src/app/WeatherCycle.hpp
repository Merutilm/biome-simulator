//
// Created by Claude Opus 5.6 on 2026-12-27.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <cstdint>
#include <glm/glm.hpp>
#include "SimSettings.hpp"

namespace merutilm::biome {

    /**
     * The weather of the moment: calm, clouds, rain, storm and back again. The sea follows the wind slowly, the ground
     * stays wet for some minutes after the rain.
     */
    class WeatherCycle {
        bool started = false;

        // 0 as the climate wants it, 0.5 rain, 1 storm
        float level = 0;

        // 0 the usual swell, 1 waves of 15 m
        float sea = 0;
        float wetness = 0;

    public:
        // s from one bad weather to the next
        static constexpr double PERIOD = 600.0;

        [[nodiscard]] float getLevel() const { return level; }

        [[nodiscard]] float getSea() const { return sea; }

        [[nodiscard]] float getWetness() const { return wetness; }

        /** The next update jumps to the weather of the time instead of moving toward it. */
        void reset() { started = false; }

        void update(float dt, double time, uint32_t seed, SimSettings::World::Weather choice);

        /** What the level moves toward at a time: of three periods one brings clouds, one rain and one a storm. */
        static float target(double time, uint32_t seed);

        /**
         * How hard it rains or snows at a place, 0 .. 1: precipitation in clouds.glsl. humidity: calc::climate_humidity;
         * level: getLevel
         */
        static float rainAt(glm::vec2 xz, float humidity, float time, uint32_t seed, float level);

        /** What the player sees, for the menu. */
        [[nodiscard]] const char *name() const;
    };
} // namespace merutilm::biome
