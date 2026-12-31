//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// The paths that animals tread into the grass, and the warrens some of them lead to. CPU reference of
// shaders/include/trails.glsl. Keep the two in lockstep.

#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include "Density.hpp"

namespace merutilm::biome::calc {

    // m, edge of the cells of which each has one place where paths may meet
    inline constexpr float TRAIL_CELL = 90.0f;

    // m, beyond this distance there is nothing of a path
    inline constexpr float TRAIL_EDGE = 4.0f;

    // of 1024 dice: a path from one place to one of its neighbours, and a warren at the place
    inline constexpr uint32_t TRAIL_CHANCE = 256;
    inline constexpr uint32_t WARREN_CHANCE = 123;

    // m, of the lawn that the animals of a warren keep short
    inline constexpr float WARREN_REACH = 8.0f;
    inline constexpr uint32_t MAX_HOLES = 5;

    struct TrailPoint {
        // m to the middle of the nearest path, below 0 on its right side; TRAIL_EDGE without one
        float distance = TRAIL_EDGE;

        // m
        float half_width = 0;

        // 0 .. 1, how bare it is trodden
        float wear = 0;
    };

    /** 0 .. 1, whether there are paths in this part of the land at all. */
    inline float trail_region(const glm::vec2 xz, const uint32_t seed) {
        return glm::smoothstep(0.0f, 0.10f, gradient_noise({xz.x / 400.0f, xz.y / 400.0f, 1.7f}, seed + 234u));
    }

    /** The plane in which the paths are straight, bent at every size and turned, so that no direction of the world shows in them. */
    inline glm::vec2 trail_plane(const glm::vec2 xz, const uint32_t seed) {
        glm::vec2 q = {0.891007f * xz.x - 0.453990f * xz.y, 0.453990f * xz.x + 0.891007f * xz.y};
        q += 22.0f * glm::vec2(gradient_noise({xz.x / 130.0f, xz.y / 130.0f, 3.1f}, seed + 231u), gradient_noise({xz.x / 130.0f, xz.y / 130.0f, 47.6f}, seed + 231u));
        q += 5.0f * glm::vec2(gradient_noise({xz.x / 31.0f, xz.y / 31.0f, 3.1f}, seed + 232u), gradient_noise({xz.x / 31.0f, xz.y / 31.0f, 47.6f}, seed + 232u));
        q += 1.2f * glm::vec2(gradient_noise({xz.x / 8.0f, xz.y / 8.0f, 3.1f}, seed + 233u), gradient_noise({xz.x / 8.0f, xz.y / 8.0f, 47.6f}, seed + 233u));
        return q;
    }

    inline uint32_t trail_dice(const glm::ivec2 cell, const uint32_t seed) { return hash_lattice({cell.x, 31, cell.y}, seed + 231u); }

    /** Place of a cell where paths meet, in the plane of trail_plane. */
    inline glm::vec2 trail_node(const glm::ivec2 cell, const uint32_t seed) {
        const uint32_t h = hash_lattice({cell.x, 32, cell.y}, seed + 231u);
        return (glm::vec2(cell) + 0.15f + 0.7f * glm::vec2(h & 1023u, (h >> 10) & 1023u) / 1023.0f) * TRAIL_CELL;
    }

    /** The neighbour to which path k of a cell leads. */
    inline glm::ivec2 trail_step(const uint32_t k) { return {k == 1u ? 0 : (k == 3u ? -1 : 1), k == 0u ? 0 : 1}; }

    /** Whether path k of a cell exists. */
    inline bool trail_open(const uint32_t dice, const uint32_t k) { return finish_hash(dice + k * 0x9E3779B9u) % 1024u < TRAIL_CHANCE; }

    /** Number of paths that meet in a cell. */
    inline uint32_t trail_meeting(const glm::ivec2 cell, const uint32_t seed) {
        const uint32_t dice = trail_dice(cell, seed);
        uint32_t meeting = 0;
        for (uint32_t k = 0; k < 4u; ++k) {
            meeting += trail_open(dice, k) ? 1u : 0u;
            meeting += trail_open(trail_dice(cell - trail_step(k), seed), k) ? 1u : 0u;
        }
        return meeting;
    }

    inline TrailPoint trail_at(const glm::vec2 xz, const uint32_t seed) {
        TrailPoint at;
        const float region = trail_region(xz, seed);
        if (region <= 0.0f) return at;
        const glm::vec2 q = trail_plane(xz, seed);
        const glm::ivec2 cell = glm::ivec2(glm::floor(q / TRAIL_CELL));
        float nearest = TRAIL_EDGE;
        float along = 0.0f, length = 1.0f;
        glm::ivec2 from = {}, to = {};
        uint32_t own = 0;
        for (uint32_t i = 0; i < 9u; ++i) {
            const glm::ivec2 there = cell + glm::ivec2(static_cast<int32_t>(i % 3u) - 1, static_cast<int32_t>(i / 3u) - 1);
            const uint32_t dice = trail_dice(there, seed);
            const glm::vec2 a = trail_node(there, seed);
            for (uint32_t k = 0; k < 4u; ++k) {
                if (!trail_open(dice, k)) continue;
                const glm::vec2 way = trail_node(there + trail_step(k), seed) - a;
                const float t = glm::clamp(glm::dot(q - a, way) / glm::dot(way, way), 0.0f, 1.0f);
                const glm::vec2 off = q - a - way * t;
                const float d = glm::length(off);
                if (d < nearest) {
                    nearest = d;
                    at.distance = off.x * way.y - off.y * way.x < 0.0f ? -d : d;
                    along = t;
                    length = glm::length(way);
                    from = there;
                    to = there + trail_step(k);
                    own = finish_hash(dice ^ (k + 1u) * 0x68E31DA4u);
                }
            }
        }
        if (nearest >= TRAIL_EDGE) return at;
        at.half_width = 0.17f + 0.13f * static_cast<float>(own & 1023u) / 1023.0f;

        // stretches that are hardly used any more grow over
        at.wear = region * (0.55f + 0.45f * static_cast<float>((own >> 10) & 1023u) / 1023.0f) *
                  glm::smoothstep(-0.30f, 0.05f, gradient_noise({xz.x / 23.0f, xz.y / 23.0f, 8.9f}, seed + 234u));

        // a path that joins no other one runs out
        if (trail_meeting(from, seed) < 2u) at.wear *= glm::smoothstep(0.0f, 14.0f, along * length);
        if (trail_meeting(to, seed) < 2u) at.wear *= glm::smoothstep(0.0f, 14.0f, (1.0f - along) * length);
        return at;
    }

    /** A warren: a few holes around the place of a cell. */
    struct Warren {
        uint32_t holes = 0;

        // in the plane of trail_plane
        std::array<glm::vec2, MAX_HOLES> at = {};
        uint32_t dice = 0;
    };

    /** The warren of a cell, without holes where there is none. */
    inline Warren warren_of(const glm::ivec2 cell, const uint32_t seed) {
        Warren warren;
        const uint32_t h = hash_lattice({cell.x, 33, cell.y}, seed + 231u);
        if (h % 1024u >= WARREN_CHANCE || trail_meeting(cell, seed) == 0u) return warren;
        warren.dice = finish_hash(h);
        warren.holes = 2u + warren.dice % 4u;
        const glm::vec2 middle = trail_node(cell, seed);
        for (uint32_t i = 0; i < warren.holes; ++i) {
            const uint32_t own = finish_hash(warren.dice + i * 0x9E3779B9u);
            const float angle = 2.4f * static_cast<float>(i) + 1.6f * static_cast<float>(own & 1023u) / 1023.0f;
            const float far = 1.6f + 0.75f * static_cast<float>(i) + 1.2f * static_cast<float>((own >> 10) & 1023u) / 1023.0f;
            warren.at[i] = middle + far * glm::vec2(std::cos(angle), std::sin(angle));
        }
        return warren;
    }

    /** Whether nobody lives in hole i any more: grass has grown over it. The first one is always in use. */
    inline bool warren_forsaken(const Warren &warren, const uint32_t i) { return i > 0u && (finish_hash(warren.dice + i * 0x9E3779B9u) >> 24 & 7u) < 5u; }

    /** 0 .. 0.5: the short lawn of a warren, up to 1: the bare earth at its holes. */
    inline float warren_at(const glm::vec2 xz, const uint32_t seed) {
        if (trail_region(xz, seed) <= 0.0f) return 0.0f;
        const glm::vec2 q = trail_plane(xz, seed);
        const glm::ivec2 cell = glm::ivec2(glm::floor(q / TRAIL_CELL));

        // the lawn does not reach beyond the edge of the cell: trail_node keeps away from it
        const Warren warren = warren_of(cell, seed);
        if (warren.holes == 0u) return 0.0f;
        const float ragged = WARREN_REACH * (1.0f + 0.9f * gradient_noise({xz.x / 4.3f, xz.y / 4.3f, 5.3f}, seed + 233u));
        float cover = 0.5f * glm::smoothstep(ragged, 0.55f * ragged, glm::length(q - trail_node(cell, seed)));
        for (uint32_t i = 0; i < warren.holes; ++i) {
            cover = std::max(cover, glm::smoothstep(2.1f, 0.9f, glm::length(q - warren.at[i]) + (warren_forsaken(warren, i) ? 0.35f : 0.0f)));
        }
        return cover;
    }
} // namespace merutilm::biome::calc
