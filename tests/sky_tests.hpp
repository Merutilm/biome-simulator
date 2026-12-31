//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <set>
#include "terrain/Wind.hpp"

namespace {
    void testWind() {
        float least = 100.0f, most = 0.0f, sum = 0.0f;
        constexpr uint32_t PLACES = 20000;
        for (uint32_t i = 0; i < PLACES; ++i) {
            const auto k = static_cast<float>(i);
            const float force = calc::wind_force({k * 13.7f - 90000.0f, k * 7.1f}, k * 0.31f, i % 2 == 0 ? 0.0f : 1.0f);
            least = std::min(least, force);
            most = std::max(most, force);
            if (i % 2 == 0) sum += force / (0.5f * static_cast<float>(PLACES));
        }
        check(least > 0.15f && most < 5.1f && most > 4.0f, "the wind blows with 0.2 to 5");
        check(sum > 0.4f && sum < 0.8f, "calm wind has the strength of before");
        for (const float far: {0.0f, 300000.0f, 10000000.0f}) {
            std::set<float> values;
            for (int32_t i = 0; i < 64 * 64; ++i) values.insert(calc::wind_hash({static_cast<int32_t>(far) / 17 + i % 64, i / 64}));
            check(values.size() > 4000, "gusts have as many strengths far from the origin");
        }
    }

    void testTreeSway() {
        constexpr float HEIGHT = 16.0f, CROWN = 0.7f * HEIGHT;
        float widest = 0.0f, gale = 0.0f, jump = 0.0f, moved = 0.0f;
        constexpr uint32_t STEPS = 6000;
        glm::vec2 before = {};
        for (uint32_t i = 0; i < STEPS; ++i) {
            const float time = static_cast<float>(i) / 60.0f;
            const calc::TreeSway sway = calc::tree_sway({120.0f, 40.0f}, HEIGHT, 1.0f, time, 0.0f, 20.0f);

            // a leaf 4 m from the trunk in the middle of the crown
            const glm::vec2 at = CROWN * sway.lean + 4.0f * sway.twist * glm::vec2(-calc::WIND_DIRECTION.y, calc::WIND_DIRECTION.x);
            if (i > 0) jump = std::max(jump, glm::distance(at, before));
            const calc::TreeSway later = calc::tree_sway({120.0f, 40.0f}, HEIGHT, 1.0f, time + 1.0f, 0.0f, 20.0f);
            moved += glm::length(CROWN * (later.lean - sway.lean) + 4.0f * (later.twist - sway.twist) * glm::vec2(-calc::WIND_DIRECTION.y, calc::WIND_DIRECTION.x)) / STEPS;
            before = at;
            widest = std::max(widest, CROWN * glm::length(sway.lean));
            gale = std::max(gale, CROWN * glm::length(calc::tree_sway({120.0f, 40.0f}, HEIGHT, 1.0f, time, 1.0f, 20.0f).lean));
        }
        std::printf("       crown: %.1f cm calm, %.1f cm gale, %.2f cm per picture, %.1f cm per second\n", 100 * widest, 100 * gale, 100 * jump, 100 * moved);
        check(widest > 0.02f && widest < 0.35f, "patches of light move by centimetres in calm wind");
        check(gale > 2.0f * widest && gale < 0.4f * CROWN, "and farther in a gale");
        check(jump < 0.01f, "they never jump");
        check(moved > 0.02f && moved < 0.12f, "one sees them move within a second");
        const calc::TreeSway bush = calc::tree_sway({5.0f, 5.0f}, 1.5f, 1.0f, 3.0f, 1.0f, 5.0f), far = calc::tree_sway({5.0f, 5.0f}, 20.0f, 1.0f, 3.0f, 1.0f, 95.0f);
        check(bush.twist == 0.0f && far.twist == 0.0f && far.lean == glm::vec2(0.0f), "bushes and what is far away stand still");
    }
} // namespace
