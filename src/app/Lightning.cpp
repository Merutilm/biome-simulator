//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "Lightning.hpp"

#include <algorithm>
#include <cmath>
#include "terrain/Density.hpp"

namespace merutilm::biome {

    float Lightning::share() { return std::uniform_real_distribution(0.0f, 1.0f)(random); }

    void Lightning::update(const float dt, const double time, const uint32_t seed, const std::function<float(glm::vec2)> &levelAt, const glm::dvec3 &camera,
                           const std::optional<glm::vec2> place) {
        // from this level of the weather on
        constexpr float THUNDERSTORM = 0.72f;
        lift = cloudLift({camera.x, camera.z}, seed);
        top = cloudTop(levelAt({camera.x, camera.z}));
        if (place && strike) {
            strike->start = time;
            return;
        }
        pause -= dt;
        if (pause > 0.0f && !place) return;

        // as many far as near ones for each ring would be all far away: rather near
        const float distance = NEAREST + (FARTHEST - NEAREST) * std::pow(share(), 1.4f), angle = 6.2831853f * share();
        const glm::vec2 around = glm::vec2(camera.x, camera.z) + distance * glm::vec2(std::cos(angle), std::sin(angle));
        const glm::vec2 xz = place.value_or(around);
        const float level = place ? 1.0f : levelAt(xz);

        // no storm there: soon another place is tried
        pause = level < THUNDERSTORM ? 1.5f : 3.0f + 13.0f * share() * share() + 6.0f * (1.0f - glm::smoothstep(THUNDERSTORM, 1.0f, level));
        if (level < THUNDERSTORM) return;
        const float ground = std::max(calc::surface_height(xz.x, xz.y, seed), 0.0f);

        // the clouds end in front of the mountains that reach up to them (cloudRoom)
        const float clouds = CLOUD_BOTTOM + cloudLift(xz, seed);
        if (ground > clouds && !place) return;
        strike = Strike{.foot = {xz.x, ground, xz.y},
                        .start = time,
                        .dice = static_cast<uint32_t>(random()) & 0xFFFFFu,
                        .bolt = place.has_value() || share() < 0.7f,
                        .clouds = clouds};
    }

    float Lightning::flicker(const float t, const uint32_t dice) {
        const uint32_t flashes = 1u + (dice & 3u);
        float light = 0.0f, start = 0.0f;
        for (uint32_t i = 0; i < flashes; ++i) {
            const float strength = i == 0u ? 1.0f : 0.35f + 0.6f * calc::dice_share(dice, 2u + 4u * i, 15u);

            // a sudden rise, a fast fall and an afterglow
            const float since = t - start;
            if (since >= 0.0f) light = std::max(light, strength * (0.8f * std::exp(-since / 0.035f) + 0.2f * std::exp(-since / 0.14f)));
            start += 0.06f + 0.12f * calc::dice_share(dice, 3u + 4u * i, 15u);
        }
        return light * (1.0f - glm::smoothstep(0.7f, static_cast<float>(DURATION), t));
    }

    float Lightning::brightness(const double time) const {
        const bool visible = strike && time >= strike->start && time < strike->start + DURATION;
        return visible ? flicker(static_cast<float>(time - strike->start), strike->dice) : 0.0f;
    }

    float Lightning::cloudLift(const glm::vec2 xz, const uint32_t seed) {
        float level;
        calc::climate_temperature_sea(xz, seed, &level);
        return std::max(level, 0.0f);
    }

    float Lightning::cloudTop(const float level) { return glm::mix(CLOUD_TOP, TOWER_TOP, glm::smoothstep(0.55f, 0.95f, level)); }

    float Lightning::belowClouds(const double height) const {
        return 1.0f - glm::smoothstep(CLOUD_BOTTOM + 400.0f, top - 200.0f, static_cast<float>(height) - lift);
    }

    float Lightning::ambient(const double time, const glm::dvec3 &camera) const {
        const float light = brightness(time);
        if (light <= 0.0f) return 0.0f;

        // the clouds between spread it
        const auto away = static_cast<float>(glm::distance(glm::dvec2(camera.x, camera.z), glm::dvec2(strike->foot.x, strike->foot.z)) / 2500.0);

        // whoever is above the clouds sees them light up below, but the sky stays as it is
        return belowClouds(camera.y) * light * (strike->bolt ? 1.0f : 0.6f) / (1.0f + away * away);
    }
} // namespace merutilm::biome
