//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include "Density.hpp"

/** Strength of the wind near the ground: the same gusts as wind.glsl. */
namespace merutilm::biome::calc {

    /** 0 .. 1 for the corner (cell) of a lattice: integers, so that the gusts are the same at any distance from the origin. */
    inline float wind_hash(const glm::ivec2 cell) {
        uint32_t h = static_cast<uint32_t>(cell.x) * 0x8da6b343u ^ static_cast<uint32_t>(cell.y) * 0xcb1ab31fu;
        h ^= h >> 16;
        h *= 0x7feb352du;
        h ^= h >> 15;
        h *= 0x846ca68bu;
        h ^= h >> 16;
        return static_cast<float>(h >> 8) / 16777216.0f;
    }

    inline float wind_noise(const glm::vec2 p) {
        const glm::vec2 fl = glm::floor(p), f = p - fl;
        const glm::ivec2 i = glm::ivec2(fl);
        const glm::vec2 u = f * f * (3.0f - 2.0f * f);
        return glm::mix(glm::mix(wind_hash(i), wind_hash(i + glm::ivec2(1, 0)), u.x),
                        glm::mix(wind_hash(i + glm::ivec2(0, 1)), wind_hash(i + glm::ivec2(1, 1)), u.x), u.y);
    }

    /** Strength of the gusts at a place (m) and a time (s): 0.2 in a lull, about 1.3 at the front of a gust. */
    inline float wind_gust(const glm::vec2 xz, const float time) {
        const glm::vec2 q = xz - WIND_DIRECTION * time * 7.0f;
        const float g = wind_noise(q / 55.0f) * 0.65f + wind_noise(q / 17.0f + 3.7f) * 0.35f;
        const float swell = wind_noise((xz - WIND_DIRECTION * time * 3.0f) / 400.0f + 11.3f);
        return 0.2f + glm::smoothstep(0.3f, 0.85f, g) * (0.5f + 0.6f * swell) + 0.15f * swell;
    }

    /** Share of the gale, 0 .. 1, at a level of the weather (WeatherCycle). */
    inline float gale_share(const float level) { return glm::smoothstep(0.25f, 1.0f, level); }

    /** wind_gust, in a gale (gale_share) two to five times as strong. */
    inline float wind_force(const glm::vec2 xz, const float time, const float gale) {
        const float calm = wind_gust(xz, time);
        if (gale <= 0.0f) return calm;
        const glm::vec2 q = xz - WIND_DIRECTION * time * 19.0f;
        const float g = wind_noise(q / 38.0f) * 0.6f + wind_noise(q / 13.0f + 5.1f) * 0.4f;
        return glm::mix(calm, 1.8f + 3.2f * glm::smoothstep(0.25f, 0.8f, g), gale);
    }

    /** How the wind bends a tree whose shape stays as it is. */
    struct TreeSway {
        // m sideways per m of height
        glm::vec2 lean = {0, 0};

        // rad, around the trunk
        float twist = 0;
    };

    /**
     * The sway of a tree at xz for its shadow: what is above the root moves with the height, which opens and closes the gaps between
     * the leaves. As far as plantSway in vegetation.vert bends the middle of the crown, but every tree swings by itself.
     * height: m, flexible: VegetationMesh::flexibility, distance: m to the camera, none beyond 90.
     */
    inline TreeSway tree_sway(const glm::vec2 xz, const float height, const float flexible, const float time, const float gale, const float distance) {
        constexpr float NEAR = 60.0f, FAR = 90.0f, LOWEST = 3.0f, TWIST = 0.020f;
        if (distance >= FAR || height < LOWEST || flexible <= 0.0f) return {};
        const glm::ivec2 spot = glm::ivec2(glm::floor(xz * 8.0f));
        const float a = 6.2831853f * wind_hash(spot), b = 6.2831853f * wind_hash({spot.y, ~spot.x});
        const float gust = wind_force(xz, time, gale), crown = 0.7f * height;
        float push = flexible * crown * crown * 0.0011f / (1.0f + crown * crown / 1225.0f) * gust * (1.0f + 0.35f * std::sin(1.7f * time + a));
        if (gale > 0.0f) push *= 1.0f + gale * (1.2f + 0.5f * std::sin(2.3f * time + b) + 0.2f * std::sin(3.9f * time + a));
        push /= 1.0f + push / (0.35f * crown + 0.01f);
        const float fade = 1.0f - glm::smoothstep(NEAR, FAR, distance);
        return {.lean = WIND_DIRECTION * push / crown * fade,
                .twist = fade * TWIST * std::sqrt(flexible) * std::min(gust, 2.0f) * (std::sin(0.9f * time + b) + 0.5f * std::sin(2.3f * time + a))};
    }
} // namespace merutilm::biome::calc
