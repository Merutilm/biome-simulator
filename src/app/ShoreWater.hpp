//
// Created by Claude Opus 5.6 on 2027-01-01.
//

#pragma once
#include <cstdint>
#include <future>
#include <glm/glm.hpp>
#include "../terrain/Breakers.hpp"

namespace merutilm::biome {

    /** The breakers of the moment, and how high they stand where the camera is, on the beach too: as water.vert draws them. */
    class ShoreWater {
        struct Climb {
            glm::vec2 at;

            // m above the sea, of the ground there and calc::shore_climb
            float ground;
            float height;
        };
        Breakers breakers = {};
        float sea = 0;
        double time = 0;
        glm::vec2 last = {};

        // of the sand under the camera: takes some ms, so it is looked for in the background
        Climb known = {.at = {1e9f, 0.0f}, .ground = 0.0f, .height = 99.0f};
        std::future<Climb> search = {};

    public:
        [[nodiscard]] const Breakers &getBreakers() const { return breakers; }

        /** Once per frame. time: scene time (s), sea: WeatherCycle::getSea, sunny: the sun dries the beach, camera: its place (m) */
        void update(double time, float sea, bool sunny, glm::vec2 camera, uint32_t seed);

        /** m that the breakers raise the water at a place, over the still sea; below the ground where the beach is dry. ground: its surface_height */
        float heightAt(const calc::TerrainColumn &column, float ground, uint32_t seed);

    private:
        /** calc::shore_climb near the last place that was asked for; until it is known, no wave gets there. */
        float climbAt(glm::vec2 xz, float ground, uint32_t seed);
    };
} // namespace merutilm::biome
