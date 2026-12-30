//
// Created by Claude Opus 5.6 on 2026-12-27.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>

/** The waves of the open sea as water_waves.glsl draws them: for the camera in and on the water. */
namespace merutilm::biome::calc {

    /** Direction (any length), wavelength (m), amplitude (m). */
    struct SeaWave {
        glm::vec2 direction;
        float length;
        float amplitude;
    };

    inline constexpr std::array<SeaWave, 5> SWELL = {{{{1.0f, 0.35f}, 23.0f, 0.26f},
                                                      {{0.7f, -0.6f}, 13.0f, 0.15f},
                                                      {{-0.25f, 1.0f}, 8.5f, 0.09f},
                                                      {{0.9f, 0.9f}, 5.3f, 0.05f},
                                                      {{-0.8f, 0.4f}, 3.1f, 0.025f}}};
    inline constexpr float SWELL_STEEPNESS = 0.55f;

    // significant height 14.3 m, from trough to crest
    inline constexpr std::array<SeaWave, 6> STORM_SEA = {{{{0.80f, 0.60f}, 270.0f, 4.0f},
                                                          {{0.95f, 0.30f}, 165.0f, 2.5f},
                                                          {{0.50f, 0.87f}, 101.0f, 1.5f},
                                                          {{0.99f, -0.10f}, 63.0f, 0.85f},
                                                          {{0.20f, 0.98f}, 39.0f, 0.50f},
                                                          {{0.72f, 0.69f}, 24.0f, 0.30f}}};
    inline constexpr float STORM_STEEPNESS = 0.85f;

    /** Share of the storm waves that shallow water leaves: they break when higher than 0.8 of the depth. */
    inline float storm_share(const float depth, const float sea) {
        return sea * std::min(1.0f, 0.055f * std::max(depth - 1.0f, 0.0f) / std::max(sea, 0.05f));
    }

    /** Displacement of the water that rests at xz; storm: storm_share. */
    inline glm::vec3 sea_offset(const glm::vec2 xz, const float t, const float swell, const float storm) {
        glm::vec3 offset(0.0f);
        const auto add = [&](const auto &waves, const float steepness, const float share) {
            for (size_t i = 0; i < waves.size(); ++i) {
                const glm::vec2 d = glm::normalize(waves[i].direction);
                const float k = 6.2831853f / waves[i].length;
                const float theta = k * glm::dot(d, xz) - std::sqrt(9.81f * k) * t + static_cast<float>(i) * 1.7f;
                const float q = share * steepness / (k * static_cast<float>(waves.size()));
                offset += glm::vec3(q * d.x * std::cos(theta), share * waves[i].amplitude * std::sin(theta), q * d.y * std::cos(theta));
            }
        };
        add(SWELL, SWELL_STEEPNESS, swell);
        if (storm > 0.0f) add(STORM_SEA, STORM_STEEPNESS, storm);
        return offset;
    }

    /** Height of the water over a point of the open sea. sea: WeatherCycle::getSea */
    inline float sea_height(const glm::vec2 xz, const float t, const float depth, const float sea) {
        const float storm = storm_share(depth, sea), swell = glm::smoothstep(0.5f, 11.0f, depth);

        // the water that is here now rests somewhere else
        glm::vec2 rest = xz;
        for (uint32_t i = 0; i < 4; ++i) {
            const glm::vec3 offset = sea_offset(rest, t, swell, storm);
            rest = xz - glm::vec2(offset.x, offset.z);
        }
        return sea_offset(rest, t, swell, storm).y;
    }
} // namespace merutilm::biome::calc
