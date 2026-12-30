//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "Footsteps.hpp"

#include <algorithm>
#include <cmath>
#include "terrain/Climate.hpp"

namespace merutilm::biome {

    std::optional<Footsteps::Step> Footsteps::update(const glm::dvec3 &at, const float yaw, const bool onGround, const double interval, const float dt) {
        // m, more in one frame is a teleport
        constexpr double JUMPED = 20.0;
        const glm::dvec2 way = {at.x - last.x, at.z - last.z};
        const double moved = glm::length(way);
        const bool landed = onGround && !grounded;
        const bool known = started && moved < JUMPED;
        last = at;
        started = true;
        grounded = onGround;
        if (!onGround || !known) return std::nullopt;

        // the faster, the longer the strides
        const double speed = moved / std::max(static_cast<double>(dt), 1e-3);
        const double stride = 0.7 + 0.14 * speed;

        // between the steps that are heard lie prints without a sound
        const double prints = std::max(std::round(speed * interval / stride), 1.0);

        // whoever hardly moves, as while stopping, makes fewer steps
        const double pace = std::min(speed / 1.5, 1.0);
        const double before = gait;
        gait = landed ? std::floor(gait) + 1.0 : gait + pace * dt / interval;
        const bool heard = std::floor(gait) > std::floor(before);
        if (!heard && std::floor(gait * prints) == std::floor(before * prints)) return std::nullopt;
        left = !left;

        // the toes point where one goes, also sideways; the feet of a jump on the spot where one looks
        const bool walking = moved > 1e-4;
        const float toes = walking ? static_cast<float>(std::atan2(way.x, way.y)) : yaw;
        const glm::dvec3 aside = glm::dvec3(std::cos(toes), 0.0, -std::sin(toes)) * (left ? HALF_GAIT : -HALF_GAIT);
        const float strength = landed ? 1.0f : static_cast<float>(glm::mix(0.35, 0.8, glm::smoothstep(1.5, 10.0, speed)));
        return Step{.at = at + aside, .yaw = toes, .strength = strength, .left = left, .heard = heard};
    }

    Ground Footsteps::groundAt(const glm::vec3 &p, const uint32_t seed, const bool underground) {
        if (underground) return Ground::ROCK;
        const glm::vec2 xz = {p.x, p.z};
        const BiomeSample sample = climate::sample(xz, p.y, 1.0f, seed);

        // the sea is ice below -7 degC (water.frag)
        if (p.y < calc::surface_height(p.x, p.z, seed) + 0.5f && p.y < 0.1f) return sample.temperature > -7.0f ? Ground::WATER : Ground::SNOW;

        // it has melted beside lava
        if (sample.temperature < -8.0f && calc::terrain_column(xz, seed).water.heat > 0.3f) return Ground::ROCK;
        if (sample.temperature < -8.0f || sample.primary == Biome::SNOWY_TAIGA) return Ground::SNOW;
        switch (sample.primary) {
            case Biome::OCEAN:
            case Biome::COAST:
            case Biome::CORAL_COAST:
            case Biome::BLACK_BEACH:
            case Biome::DUNES:
            case Biome::CANYON:
            case Biome::DESERT: return Ground::SAND;
            case Biome::RAINFOREST:
            case Biome::AUTUMN:
            case Biome::BIRCH:
            case Biome::GINKGO:
            case Biome::DRY_FOREST:
            case Biome::CLOUD_FOREST:
            case Biome::BAMBOO:
            case Biome::CONIFEROUS:
            case Biome::REDWOOD: return Ground::LEAVES;
            case Biome::ALPINE:
            case Biome::EXTREME:
            case Biome::BADLANDS:
            case Biome::GRAVEL_DESERT:
            case Biome::SALT_FLAT:
            case Biome::VOLCANIC: return Ground::ROCK;
            default: return Ground::GRASS;
        }
    }
} // namespace merutilm::biome
