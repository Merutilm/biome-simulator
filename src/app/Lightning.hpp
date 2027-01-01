//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <cstdint>
#include <functional>
#include <glm/glm.hpp>
#include <optional>
#include <random>

namespace merutilm::biome {

    /** The lightning of the storms around the camera, near and far: now and then a strike, half a second of flicker. */
    class Lightning {
    public:
        struct Strike {
            // where it meets the ground or the sea, y: height there (m)
            glm::dvec3 foot = {};

            // s, scene time of its first flash
            double start = 0;

            // form of the bolt and rhythm of the flashes, < 2^20
            uint32_t dice = 0;

            // false: it stays in the clouds
            bool bolt = true;

            // m, height of the bottom of the clouds there
            float clouds = 0;
        };

        // m, within which it strikes
        static constexpr float NEAREST = 350.0f;
        static constexpr float FARTHEST = 9000.0f;

        // m above cloudLift, the layer of the clouds, as in weather_fields.glsl
        static constexpr float CLOUD_BOTTOM = 2000.0f;
        static constexpr float CLOUD_TOP = 4800.0f;
        static constexpr float TOWER_TOP = 12500.0f;

        // s, from the first flash to darkness
        static constexpr double DURATION = 0.9;

    private:
        std::minstd_rand random{20261228u};
        std::optional<Strike> strike = std::nullopt;

        // s until the next one
        float pause = 3.0f;

        // m, cloudLift at the camera
        float lift = 0;

        // m above cloudLift, how high the clouds reach at the camera
        float top = CLOUD_TOP;

    public:
        /** The newest strike, also after it has faded: its thunder comes later. */
        [[nodiscard]] const std::optional<Strike> &getStrike() const { return strike; }

        /** levelAt: WeatherCycle::levelAt for a place (x, z). place (x, z), for the capture hooks: one strike there that never fades. */
        void update(float dt, double time, uint32_t seed, const std::function<float(glm::vec2)> &levelAt, const glm::dvec3 &camera,
                    std::optional<glm::vec2> place = std::nullopt);

        /** 0 .. 1, brightness of the channel at a time. */
        [[nodiscard]] float brightness(double time) const;

        /** Light of the flash on the land and the sky around the camera, about 0 .. 1. */
        [[nodiscard]] float ambient(double time, const glm::dvec3 &camera) const;

        /** m by which the plateaus raise the layer of the clouds over a place: cloudLift in clouds.glsl. */
        static float cloudLift(glm::vec2 xz, uint32_t seed);

        /** m, how high the clouds reach at a level of the weather (WeatherCycle): cloudTop in weather_fields.glsl. */
        static float cloudTop(float level);

        /**
         * For a height (m) at the camera: 1 below the clouds .. 0 above them, where neither rain nor the light on the land nor the
         * thunder of a storm arrives. A mountain that stands in a thundercloud lies below most of it.
         */
        [[nodiscard]] float belowClouds(double height) const;

        /** The flashes of a strike t s after the first one: up to four through the same channel, each fading fast. */
        static float flicker(float t, uint32_t dice);

    private:
        [[nodiscard]] float share();
    };
} // namespace merutilm::biome
