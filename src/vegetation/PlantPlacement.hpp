//
// Created by Claude Opus 5.6 on 2026-12-26.
//

#pragma once
#include <cstdint>
#include <vector>
#include <glm/glm.hpp>

namespace merutilm::biome {

    /** One tree, shrub, boulder or log. position: slightly below the surface. */
    struct Plant {
        glm::dvec3 position;
        float yaw = 0;
        float scale = 1;
        float tint = 1;
        uint16_t species = 0;
        uint8_t variant = 0;
    };

    static constexpr double PLANT_CELL = 64.0; // m, edge of a placement cell

    /** Pure, thread-safe: the trees, or the understory (shrubs), of one cell, chosen by the climate of each spot. */
    std::vector<Plant> placePlants(uint32_t seed, glm::ivec2 cell, bool understory);
} // namespace merutilm::biome
