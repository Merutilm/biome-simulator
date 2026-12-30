//
// Created by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include "Density.hpp"

// Mirror of passages.glsl: the hollow of a cave that a vertical line meets, for the map of the caves.
namespace merutilm::biome {

    struct Passage {
        enum class Kind : uint32_t {
            NONE, OPEN,

            // above the ground
            OUTSIDE
        };
        Kind kind = Kind::NONE;

        // m: world y of what one stands on
        float ground = 0;

        // m between the asked level and the hollow, 0: the level lies in it
        float away = 0;

        // it belongs to a pit or an entrance
        bool daylight = false;
    };

    /** passageColor in cave_map.comp: of the ground of a passage at a height above the listener's feet. */
    struct PassageTint {
        // m
        float height;
        glm::vec3 color;
    };
    inline constexpr std::array<PassageTint, 5> PASSAGE_TINTS = {{{-25.0f, {0.17f, 0.27f, 0.54f}},
                                                                  {-8.0f, {0.22f, 0.56f, 0.62f}},
                                                                  {0.0f, {0.93f, 0.80f, 0.54f}},
                                                                  {8.0f, {0.88f, 0.48f, 0.26f}},
                                                                  {25.0f, {0.62f, 0.20f, 0.30f}}}};

    // places under the open sky, and where daylight falls through a pit or an entrance
    inline constexpr glm::vec3 OUTSIDE_COLOR = {0.42f, 0.50f, 0.40f};
    inline constexpr glm::vec3 DAYLIGHT_COLOR = {0.78f, 0.93f, 1.00f};

    namespace calc {

        /**
         * The hollow at the level, or else the nearest one up to 25 m above or below it. Its ground is sought 100 m
         * down at most. Squeezes count only at the level: most of them lead nowhere.
         */
        inline Passage passage_at(const TerrainColumn &column, const float level, const uint32_t seed) {
            // m; a passage is at least 5.6 m high
            constexpr float STEP = 2.5f;
            constexpr int32_t REACH = 10, DEEPEST = 40;

            // m: voxels too coarse for caves and pits, and only for caves
            constexpr float BARE = 16.0f, PITS = 8.0f;
            const auto air = [&](const float y) { return terrain_density(column, y, seed) < 0.0f; };
            const auto outside = [&](const float y) { return y > column.height - 200.0f && terrain_density(column, y, seed, BARE) < 0.0f; };
            if (outside(level)) {
                return {.kind = Passage::Kind::OUTSIDE, .ground = column.height, .daylight = true};
            }
            float open = level;
            bool found = air(level);
            for (int32_t i = 0; i < 2 * REACH && !found; ++i) {
                // below first: one falls into it
                open = level + static_cast<float>(i / 2 + 1) * (i % 2 == 0 ? -STEP : STEP);
                found = air(open) && squeeze_density({column.xz.x, open, column.xz.y}, seed) >= 0.0f;
            }

            // beside the level it may be the open air over the ground
            if (!found || (open != level && outside(open))) return {.kind = Passage::Kind::NONE, .ground = level};

            float rock = open - STEP;
            for (int32_t i = 0; i < DEEPEST && air(rock); ++i) rock -= STEP;
            float above = rock + STEP;
            for (uint32_t i = 0; i < 4; ++i) {
                const float middle = 0.5f * (rock + above);
                (air(middle) ? above : rock) = middle;
            }
            const float ground = 0.5f * (rock + above);

            // m: over the stones on the ground
            const bool daylight = terrain_density(column, ground + 2.0f, seed, PITS) < 0.0f;
            return {.kind = Passage::Kind::OPEN, .ground = ground, .away = std::abs(open - level), .daylight = daylight};
        }
    } // namespace calc
} // namespace merutilm::biome
