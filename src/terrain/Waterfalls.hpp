//
// Created by Claude Opus 5.6 on 2026-12-27.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <cstdint>
#include <glm/glm.hpp>
#include <optional>
#include <vector>

namespace merutilm::biome {

    /** A step of a river (carve_water): the water falls from the lip into the pool below it. */
    struct Waterfall {
        // middle of the lip before lip_shift moved it
        glm::vec2 lip = {};

        // horizontal, against the flow, unit length
        glm::vec2 upstream = {1.0f, 0.0f};

        // water levels above and below (m)
        float upper = 0;
        float lower = 0;

        // half the width of the water at the lip (m)
        float halfWidth = 0;

        [[nodiscard]] float drop() const { return upper - lower; }
    };

    /** The waterfalls within radius (m) of a point, higher than about 4 m. */
    std::vector<Waterfall> waterfallsNear(uint32_t seed, glm::vec2 centre, float radius);

    /** The nearest one, at most maxDistance away. */
    std::optional<Waterfall> nearestWaterfall(uint32_t seed, glm::vec2 near, float maxDistance);
} // namespace merutilm::biome
