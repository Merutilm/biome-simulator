//
// Created by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <cstdint>
#include <vector>
#include <glm/glm.hpp>
#include "TreeGenerator.hpp"

namespace merutilm::biome {

    /** What stands or hangs in a cave. position: where its axis meets the rock (columns: the floor). */
    struct CaveObject {
        glm::dvec3 position;
        CaveSpecies kind = CaveSpecies::STALACTITE;

        // dripstones: m, including the part sunk into the rock; the others: scale of the mesh
        float length = 1;

        // dripstones: at the root (m); the others: as length
        float radius = 0.1f;
        float yaw = 0;
        float tint = 1;
        uint8_t variant = 0;
    };

    static constexpr float CAVE_CELL = 64.0f; // m, edge of a placement cell

    /**
     * Pure, thread-safe: what the biomes of the caves (climate::cave_shares) have in one cell (cell x 64 m).
     * Dripstones belong to the cell of their ceiling, only in damp limestone: water dripping from a stalactite grows the
     * stalagmite right below it, until both meet in a column; in the ice caves they are of ice. Crystals, mushrooms, basalt
     * columns and boulders belong to the cell of the floor (or ceiling, or wall) they grow on.
     */
    std::vector<CaveObject> placeCaveObjects(uint32_t seed, glm::ivec3 cell);
} // namespace merutilm::biome
