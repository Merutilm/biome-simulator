//
// Created by Claude Opus 5.6 on 2026-12-27.
//

#include "WeatherCycle.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/glm.hpp>

namespace merutilm::biome {

    void WeatherCycle::update(const float dt, const double time, const uint32_t seed, const SimSettings::World::Weather choice) {
        using Weather = SimSettings::World::Weather;

        // s for the whole way
        constexpr float RISE = 40.0f, SEA_RISE = 70.0f, DRYING = 400.0f;
        const float wanted = choice == Weather::STORM ? 1.0f : choice == Weather::CYCLE ? target(time, seed) : 0.0f;
        const auto toward = [](const float value, const float goal, const float step) { return value + std::clamp(goal - value, -step, step); };
        level = started ? toward(level, wanted, dt / RISE) : wanted;
        const float waves = glm::smoothstep(0.55f, 1.0f, level);
        sea = started ? toward(sea, waves, dt / SEA_RISE) : waves;
        const float rain = glm::smoothstep(0.3f, 0.6f, level);
        wetness = started ? std::max(wetness - dt / DRYING, rain) : rain;
        started = true;
    }

    float WeatherCycle::target(const double time, const uint32_t seed) {
        constexpr std::array PEAKS = {0.3f, 0.65f, 1.0f};
        const double periods = std::max(time, 0.0) / PERIOD;
        const auto index = static_cast<uint32_t>(periods);
        const auto phase = static_cast<float>(periods - std::floor(periods));

        // each block of three in another order: first one of them, then one of the two directions
        const uint32_t order = ((index / 3u) * 0x9E3779B9u ^ seed * 0x85EBCA6Bu) >> 13;
        const uint32_t turn = (order & 1u) != 0u ? index % 3u : 2u - index % 3u;
        const float peak = PEAKS[(turn + (order >> 1)) % 3u];
        return peak * glm::smoothstep(0.35f, 0.5f, phase) * (1.0f - glm::smoothstep(0.85f, 1.0f, phase));
    }

    const char *WeatherCycle::name() const {
        return level < 0.12f ? "맑음" : level < 0.4f ? "흐림" : level < 0.8f ? "비" : "폭풍";
    }
} // namespace merutilm::biome
