//
// Created by Claude Opus 5.6 on 2026-12-26.
//

#pragma once
#include <cstdint>
#include <optional>
#include <vector>
#include <glm/glm.hpp>
#include "../terrain/BiomeTable.hpp"

namespace merutilm::biome {

    /** One tree, shrub, boulder or log. position: slightly below the surface. */
    struct Plant {
        glm::dvec3 position;
        float yaw = 0;
        float scale = 1;
        float tint = 1;
        uint16_t species = 0;
        uint8_t variant = 0;

        // [trees] damp, temperature

        // [ground] slope, ground, soil

        // 0 .. 127, climate::snow_load
        uint8_t snow = 0;

        // the rain falls as snow there
        bool frozen = false;

    };

    static constexpr double PLANT_CELL = 64.0; // m, edge of a placement cell

    /** Pure, thread-safe: the trees, or the understory (shrubs), of one cell, chosen by the climate of each spot. */
    std::vector<Plant> placePlants(uint32_t seed, glm::ivec2 cell, bool understory);

    /** The species of a tree on the land of a biome away from coasts, by lot (random: 0 .. 1); climate: climate::species_climate. */
    std::optional<size_t> treeSpeciesAt(Biome biome, glm::vec2 climate, float random);
} // namespace merutilm::biome
