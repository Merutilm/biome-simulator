//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <glm/glm.hpp>
#include <vector>
#include "PlantPlacement.hpp"

namespace merutilm::biome {

    /** A stone in shallow water: some look out of it, the rest lies just below the surface. */
    struct WaterStone {
        glm::dvec2 at;

        // m, half its width where the water touches it
        float radius;

        // m, its top over the water, < 0: covered
        float above;

        // m, height of the water
        float level;

        // m/s
        glm::vec2 flow;

        // the sea, not a river or a lake
        bool sea;
        Plant plant;
    };

    /** Pure, thread-safe: the stones in the rivers, on the banks of the lakes and before rocky coasts, in one cell (PLANT_CELL). */
    std::vector<WaterStone> placeWaterStones(uint32_t seed, glm::ivec2 cell);

    /** Pure: those of all cells within reach of a point. */
    std::vector<WaterStone> waterStonesNear(uint32_t seed, glm::dvec2 centre, double reach);
} // namespace merutilm::biome
