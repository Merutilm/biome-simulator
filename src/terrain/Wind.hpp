//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <algorithm>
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
} // namespace merutilm::biome::calc
