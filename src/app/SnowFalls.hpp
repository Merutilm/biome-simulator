//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <cstdint>
#include <glm/glm.hpp>
#include <optional>
#include <random>
#include <span>
#include <vector>
#include "vegetation/SnowHost.hpp"

namespace merutilm::biome {

    /**
     * Snow that slides off the boughs around the camera: now and then in calm air, one after the other in a gale. A bough that has
     * let it go stays bare for some minutes.
     */
    class SnowFalls {
    public:
        struct Fall {
            glm::dvec3 from = {};

            // m, height of the ground below
            float ground = 0;

            // m/s
            glm::vec2 drift = {};

            // m, half the width of the bough
            float size = 0;

            // s
            float age = 0;
        };

        // m, trees that take part
        static constexpr float REACH = 40.0f;

        // s, from the first clump to the last powder
        static constexpr float DURATION = 7.0f;
        static constexpr uint32_t MOST_CALM = 3;
        static constexpr uint32_t MOST = 16;
        static constexpr uint32_t REMEMBERED = 64;

    private:
        struct Bare {
            uint64_t host = 0;
            uint32_t bough = 0;
            glm::dvec3 at = {};

            // s until snow lies on it again
            float left = 0;
        };

        std::minstd_rand random{20261231u};
        std::vector<Fall> falls = {};

        // the oldest first
        std::vector<Bare> bare = {};
        BareBoughs boughs = {};

        // until the next one, 1: PAUSE in calm air
        float patience = 0.6f;

    public:
        [[nodiscard]] const std::vector<Fall> &getFalls() const { return falls; }

        [[nodiscard]] const BareBoughs &getBareBoughs() const { return boughs; }

        /**
         * hosts: the trees in sight within REACH. nearest, for the capture hooks: now lets go the bough whose distance from the camera
         * is nearest to it (m).
         */
        void update(float dt, float time, float gale, uint32_t seed, const glm::dvec3 &camera, std::span<const SnowHost> hosts,
                    std::optional<float> nearest = std::nullopt);

    private:
        [[nodiscard]] float share();

        [[nodiscard]] bool isBare(uint64_t host, uint32_t bough) const;

        /** After some minutes snow lies again on what is out of sight, sooner when there are too many bare ones. */
        void regrow(float dt, const glm::dvec3 &camera, std::span<const SnowHost> hosts);

        /** false: the bough lies on the ground. */
        bool letGo(const SnowHost &host, uint32_t bough, float time, float gale, uint32_t seed);
    };
} // namespace merutilm::biome
