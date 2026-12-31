//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#pragma once
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include "terrain/Density.hpp"

namespace merutilm::biome {

    /** The k-th random share (0 .. 1) of a group or an animal. */
    inline float part(const uint32_t dice, const int32_t k) { return calc::dice_share(calc::hash_lattice({k, 17, 3}, dice), 8u, 1023u); }

    /** The same angle between -pi and pi. */
    inline float wrapped(const float angle) { return angle - 6.2831853f * std::floor(angle / 6.2831853f + 0.5f); }

    /** A value that has come closer to its target; after some seconds 63 % of the way is done. */
    inline float follow(const float value, const float target, const float dt, const float seconds) {
        return value + (target - value) * (1.0f - std::exp(-dt / seconds));
    }

    /** Smooth wandering between -1 and 1 with a rhythm of its own for each key. */
    inline double wander(const double time, const uint32_t dice, const int32_t key) {
        const double a = part(dice, key), b = part(dice, key + 1), c = part(dice, key + 2);
        return 0.6 * std::sin(time * (0.35 + 0.5 * a) + 6.283185307179586 * b) + 0.4 * std::sin(time * (0.9 + 0.8 * c) + 6.283185307179586 * a);
    }

    /**
     * How far (0 .. 1) a short movement has come that happens once in so many seconds, each time at another moment; 0 between two
     * of them. luck: tells the animals apart, key: one movement from the other ones; length: s that it takes
     */
    inline float fidget(const float time, const float luck, const int32_t key, const float every, const float length) {
        const float slot = std::floor(time / every);
        const uint32_t dice = calc::hash_lattice({static_cast<int32_t>(slot), key, static_cast<int32_t>(luck * 1024.0f)}, 941u);
        const float x = (time - every * slot - calc::dice_share(dice, 8u, 1023u) * (every - length)) / length;
        return x > 0.0f && x < 1.0f ? x : 0.0f;
    }
} // namespace merutilm::biome
