//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <cstdint>
#include <vector>
#include "PlantPlacement.hpp"

namespace merutilm::biome {

    // m around a hole in which no shrub grows
    static constexpr float BURROW_CLEARING = 1.6f;

    /** Pure, thread-safe: the holes of the warrens (terrain/Trails.hpp) in one placement cell, on dry and level ground. */
    std::vector<Plant> placeBurrows(uint32_t seed, glm::ivec2 cell);
} // namespace merutilm::biome
