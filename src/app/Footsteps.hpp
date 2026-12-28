//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
//

#pragma once
#include <cstdint>
#include <glm/glm.hpp>
#include <optional>

namespace merutilm::biome {

    /** What a foot steps on. */
    enum class Ground : uint32_t { SNOW, SAND, GRASS, LEAVES, ROCK, WATER };

    /** The steps of whoever walks with the camera. */
    class Footsteps {
    public:
        struct Step {
            // under the sole
            glm::dvec3 at = {};

            // rad, direction of the toes as FlyCamera::yaw
            float yaw = 0;

            // 0 .. 1: sneaking .. landing after a fall
            float strength = 0;
            bool left = false;

            // at high speed only some of the steps sound: nobody hears ten boots per second
            bool heard = false;
        };

    private:
        // m, half of the distance between the feet
        static constexpr double HALF_GAIT = 0.11;
        glm::dvec3 last = {};

        // steps that were heard so far, with the share of the next one
        double gait = 0;
        bool left = false;
        bool grounded = true;
        bool started = false;

    public:
        /**
         * Once per frame. at: the point of the ground below the camera; onGround: neither flying nor in the air;
         * interval: s between two steps that are heard.
         * Returns the step that was made, if any.
         */
        std::optional<Step> update(const glm::dvec3 &at, float yaw, bool onGround, double interval, float dt);

        [[nodiscard]] double getGait() const { return gait; }

        /** The ground at a height above xz, p.y: as ground biomes and snowOnGround of the shaders have it. underground: in a cave. */
        static Ground groundAt(const glm::vec3 &p, uint32_t seed, bool underground);
    };
} // namespace merutilm::biome
