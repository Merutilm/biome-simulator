//
// Created by Claude Opus 5.6 on 2026-12-26.
//

#pragma once
#include <cstdint>
#include <vector>
#include <glm/glm.hpp>
#include "TreeGenerator.hpp"

namespace merutilm::biome {

    /** One stalactite, stalagmite or column. position: where its axis meets the rock (columns: the floor). */
    struct Dripstone {
        glm::dvec3 position;
        DripstoneKind kind = DripstoneKind::STALACTITE;
        float length = 1; // m, including the part sunk into the rock
        float radius = 0.1f; // at the root (m)
        float yaw = 0;
        float tint = 1;
        uint8_t variant = 0;
    };

    static constexpr float DRIPSTONE_CELL = 64.0f; // m, edge of a placement cell

    /**
     * Pure, thread-safe: the dripstones whose ceilings lie in one cell (cell x 64 m). Only in damp limestone caves:
     * water dripping from a stalactite grows the stalagmite right below it, until both meet in a column.
     */
    std::vector<Dripstone> placeDripstones(uint32_t seed, glm::ivec3 cell);
} // namespace merutilm::biome
