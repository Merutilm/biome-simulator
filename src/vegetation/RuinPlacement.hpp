//
// Created by Claude Opus 5.6 on 2026-12-26.
//

#pragma once
#include <optional>
#include <vector>
#include "PlantPlacement.hpp"

namespace merutilm::biome {

    enum class RuinKind : uint8_t { CIRCLE, TEMPLE };

    /** Remains of a stone circle or a temple (STRUCTURES_DESIGN.md). */
    struct RuinSite {
        glm::dvec2 centre;
        float radius;  // m, everything stands inside
        float top;     // height of the top of the standing stones: the same for all of them, whatever the ground does
        float yaw;     // of the axis
        RuinKind kind;
        uint32_t hash; // random bits of the site
    };

    static constexpr double RUIN_GRID = 900.0; // m, at most one site in each cell of this grid

    /** Pure: the site in one cell of the grid, if there is one. */
    std::optional<RuinSite> ruinSite(uint32_t seed, glm::ivec2 gridCell);

    /** Pure: the sites that reach into the circle around centre. */
    std::vector<RuinSite> ruinsNear(uint32_t seed, glm::dvec2 centre, double reach);

    /** Pure, thread-safe: the stones of the ruins in one placement cell (PLANT_CELL). */
    std::vector<Plant> placeRuins(uint32_t seed, glm::ivec2 cell);

    /** The site closest to a point (some 30 km at most). */
    std::optional<RuinSite> findRuin(uint32_t seed, glm::dvec2 near);
} // namespace merutilm::biome
