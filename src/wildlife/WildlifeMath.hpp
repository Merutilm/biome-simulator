//
// Created by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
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
} // namespace merutilm::biome
