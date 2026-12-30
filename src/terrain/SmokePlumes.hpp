//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

namespace merutilm::biome {

    /** Smoke over a crater with lava, or steam over hot springs and where lava runs into the sea. SmokePlume in volcanic_smoke.glsl. */
    struct SmokePlume {
        // xyz: middle of the opening, w: its radius (m)
        glm::vec4 vent = {};

        // x: how steeply it rises (m of height at 1 m downwind), y: optical depth across the opening, z: s until it thins out,
        // w: 0 white steam .. 1 dark ash
        glm::vec4 nature = {};

        // x: radius of the lava that lights it from below (m), 0: none, y: random number of its own, 0 .. 1000
        glm::vec4 glow = {};
    };

    /** The plumes within radius (m) of a point, the nearest first, at most limit. */
    std::vector<SmokePlume> smokePlumesNear(uint32_t seed, glm::vec2 centre, float radius, size_t limit);

    /** The steam over the hot springs within radius (m) of a point, the nearest first, at most limit. Every lake has a place or two where it rises. */
    std::vector<SmokePlume> springPlumesNear(uint32_t seed, glm::vec2 centre, float radius, size_t limit);

    /** Both kinds together, the nearest first, at most limit: the volcanoes as far as radius (m), the springs only near the point. */
    std::vector<SmokePlume> allPlumesNear(uint32_t seed, glm::vec2 centre, float radius, size_t limit);
} // namespace merutilm::biome
