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

        // fallen trunks: rad, how steeply it rises to where its yaw points (x' of the mesh)
        float tilt = 0;

        // for the moss and what else grows on trees: 0 dry or icy .. 1, and deg C
        float damp = 0;
        float temperature = 0;

        // the ground around it: its slope, its height above the position (m), groundSoil; without soil it floats, lies on others or stands in the sea
        glm::vec2 slope = {0, 0};
        float ground = 0;
        uint32_t soil = UINT32_MAX;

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
