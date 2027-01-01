//
// Created by Claude Opus 5.6 on 2026-12-27.
//

#include "WeatherCycle.hpp"

#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include "terrain/Density.hpp"

namespace merutilm::biome {

    namespace {
        // WEATHER_SPREAD in weather_fields.glsl
        constexpr float SPREAD = 2.5f;

        /** m to add to a place to follow the weather that drifts over it: cloudWind in weather_fields.glsl, WIND_DIRECTION */
        glm::vec2 drift(const float time) { return -11.7f * time * calc::WIND_DIRECTION * 0.6f; }
    } // namespace

    void WeatherCycle::update(const float dt, const double time, const uint32_t seed, const Choice choice, const glm::vec2 xz) {
        // s for the whole way
        constexpr float RISE = 15.0f, SEA_RISE = 50.0f, DRYING = 400.0f;

        // m, more in one frame is a teleport: there the weather is another one at once
        constexpr float JUMPED = 1500.0f;
        if (glm::distance(xz, last) > JUMPED) started = false;
        last = xz;
        const float wanted = levelAt(xz, time, seed, choice);
        const auto toward = [](const float value, const float goal, const float step) { return value + std::clamp(goal - value, -step, step); };
        level = started ? toward(level, wanted, dt / RISE) : wanted;
        const float waves = glm::smoothstep(0.55f, 1.0f, level);
        sea = started ? toward(sea, waves, dt / SEA_RISE) : waves;
        const float rain = glm::smoothstep(0.3f, 0.6f, level);
        wetness = started ? std::max(wetness - dt / DRYING, rain) : rain;
        started = true;
    }

    float WeatherCycle::levelAt(const glm::vec2 xz, const double time, const uint32_t seed, const Choice choice) {
        return levelAt(xz, time, seed, choice, choice == Choice::CYCLE ? calc::climate_humidity(xz, seed) : 0.0f);
    }

    float WeatherCycle::levelAt(const glm::vec2 xz, const double time, const uint32_t seed, const Choice choice, const float humidity) {
        if (choice != Choice::CYCLE) return choice == Choice::STORM ? 1.0f : 0.0f;
        const auto t = static_cast<float>(time);
        const glm::vec2 at = xz + drift(t);
        const float system = calc::gradient_noise({at / (85000.0f * SPREAD), t / 4000.0f}, seed + 304u);
        const glm::vec2 bent = at + system * SPREAD * glm::vec2(38000.0f, -27000.0f);
        const float front = 0.75f * system + 0.55f * calc::gradient_noise({bent / (21000.0f * SPREAD), t / 1000.0f}, seed + 305u) +
                            0.25f * calc::gradient_noise({bent / (7300.0f * SPREAD), t / 700.0f}, seed + 306u);
        const float more = 0.20f * glm::smoothstep(0.75f, 1.0f, humidity);
        return glm::smoothstep(0.05f - more, 0.42f - more, front) * moisture(humidity);
    }

    float WeatherCycle::rainAt(const glm::vec2 xz, const float humidity, const float time, const uint32_t seed, const float level) {
        const float shower = glm::smoothstep(0.26f, 0.40f, calc::gradient_noise({(xz + drift(time)) / (9000.0f * SPREAD), time / 1500.0f}, seed + 302u)) *
                             moisture(humidity);
        const float cover = calc::fbm({(xz + drift(time)) / (22000.0f * SPREAD), 0.3f}, 3, seed + 301u);
        const float coverage = glm::mix(glm::clamp(-0.3f + 0.35f * humidity + 0.55f * cover, 0.0f, 0.55f), 0.6f, shower);
        return std::max(glm::smoothstep(0.47f, 0.55f, coverage), glm::smoothstep(0.3f, 0.6f, level));
    }

    float WeatherCycle::groundWetnessAt(const glm::vec2 xz, const double time, const uint32_t seed, const Choice choice) const {
        constexpr uint32_t SAMPLES = 7;
        constexpr float DRYING = 900.0f;
        const float humidity = calc::climate_humidity(xz, seed);
        float result = choice == Choice::STORM ? wetness : 0.0f;
        for (uint32_t i = 0; i < SAMPLES; ++i) {
            const float age = static_cast<float>(i) / SAMPLES;
            const double then = time - static_cast<double>(age * DRYING);
            const float rain = rainAt(xz, humidity, static_cast<float>(then), seed, levelAt(xz, then, seed, choice));
            result = std::max(result, rain * (1.0f - age * age));
        }
        return result;
    }

    TextKey WeatherCycle::describe(const glm::vec2 xz, const double time, const uint32_t seed, const Choice choice) {
        const float bad = levelAt(xz, time, seed, choice);

        // a shower is as good as rain
        return nameOf(std::max(bad, 0.5f * rainAt(xz, calc::climate_humidity(xz, seed), static_cast<float>(time), seed, bad)));
    }

    TextKey WeatherCycle::nameOf(const float level) {
        using enum TextKey;
        return level < 0.12f ? SKY_CLEAR : level < 0.4f ? SKY_CLOUDY : level < 0.8f ? SKY_RAIN : SKY_STORM;
    }
} // namespace merutilm::biome
