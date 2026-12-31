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
} // namespace
