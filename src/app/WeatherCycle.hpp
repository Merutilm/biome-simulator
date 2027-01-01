//
// Created by Claude Opus 5.6 on 2026-12-27.
//

#pragma once
#include <cstdint>
#include <glm/glm.hpp>
#include "../localization/TextKey.hpp"
#include "SimSettings.hpp"

namespace merutilm::biome {

    /**
     * The weather where the camera is: fronts drift over the land and bring clouds, rain or a storm, but not to the deserts.
     * The sea follows the wind slowly, the ground stays wet for some minutes after the rain.
     */
    class WeatherCycle {
        bool started = false;

        // 0 as the climate wants it, 0.5 rain, 1 storm
        float level = 0;

        // 0 the usual swell, 1 waves of 15 m
        float sea = 0;
        float wetness = 0;
        glm::vec2 last = {};

    public:
        using Choice = SimSettings::World::Weather;

        // m, more in one frame is a teleport: there the weather is another one at once
        static constexpr float JUMPED = 1500.0f;

        [[nodiscard]] float getLevel() const { return level; }

        [[nodiscard]] float getSea() const { return sea; }

        [[nodiscard]] float getWetness() const { return wetness; }

        /** The next update jumps to the weather of the time instead of moving toward it. */
        void reset() { started = false; }

        /** xz: of the camera */
        void update(float dt, double time, uint32_t seed, Choice choice, glm::vec2 xz);

        /** The level at any place: stormAt in clouds.glsl. */
        static float levelAt(glm::vec2 xz, double time, uint32_t seed, Choice choice);

        /** The same where the humidity (calc::climate_humidity) is known already. */
        static float levelAt(glm::vec2 xz, double time, uint32_t seed, Choice choice, float humidity);

        /** Share of the bad weather that gets to a place, 0 .. 1: moisture in weather_fields.glsl */
        static float moisture(float humidity) { return glm::smoothstep(0.20f, 0.38f, humidity); }

        /**
         * How hard it rains or snows at a place, 0 .. 1: precipitation in clouds.glsl. humidity: calc::climate_humidity;
         * level: getLevel
         */
        static float rainAt(glm::vec2 xz, float humidity, float time, uint32_t seed, float level);

        /** How wet the rain of the last quarter of an hour left open ground, 0 .. 1: rainWetness in clouds.glsl. */
        [[nodiscard]] float groundWetnessAt(glm::vec2 xz, double time, uint32_t seed, Choice choice) const;

        /** What the player sees, for the menu. */
        [[nodiscard]] TextKey name() const { return nameOf(level); }

        static TextKey nameOf(float level);

        /** nameOf for any place, with the showers. */
        static TextKey describe(glm::vec2 xz, double time, uint32_t seed, Choice choice);
    };
} // namespace merutilm::biome
