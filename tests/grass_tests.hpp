//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Tests of the trodden grass, of dew and of frost: part of placement_tests.cpp.

#pragma once
#include <algorithm>
#include "terrain/Rime.hpp"
#include "vegetation/TroddenMap.hpp"

namespace {
    void testTrodden() {
        // m: one place far from the origin, on the seam of two texels, chunks and repeats of the map
        const glm::dvec2 seam = {-65536.0 * 4.0, 128.0 * 700.0};
        const auto shareAt = [](const TroddenMap &map, const glm::dvec2 p, const double time, glm::vec2 *way = nullptr) {
            const glm::ivec2 texel = glm::ivec2(glm::floor(p / TroddenMap::TEXEL)), wrapped = texel & static_cast<int32_t>(TroddenMap::SIDE - 1);
            glm::vec2 toward;
            const float share = calc::press_share(map.row(static_cast<uint32_t>(wrapped.y))[wrapped.x], texel, time, 0.5f, toward);
            if (way) *way = toward;
            return share;
        };

        const glm::vec2 toward = glm::normalize(glm::vec2(-0.3f, 0.7f));
        const Press packed = calc::pack_press({-5, 77}, 1234.56, toward, 0.8f, {0.0f, -1.0f}, 0.25f, 240.0f);
        glm::vec2 way;
        check(std::abs(calc::press_age(packed, 1264.56) - 30.0f) < 0.03f, "a press knows its age");
        check(std::abs(calc::press_age(packed, 1234.56 + 25000.0) - (25000.0f - 1048576.0f / 50.0f)) < 0.05f, "its stamps repeat after 5.8 h");
        check(calc::press_share(packed, {-5, 77}, 1244.0, 0.5f, way) > 0.5f && glm::dot(way, toward) > 0.999f, "a press keeps its direction");
        check(calc::press_share(packed, {-5 + 512, 77}, 1244.0, 0.5f, way) == 0.0f, "a press counts in its own tile only");

        // sinks and rises without a jump, whatever was there before
        float jump = 0, rises = 0, last = calc::trodden_share(0.3f, 0.9f, 180.0f, 0.0f, 0.7f);
        for (float age = 0.001f; age < 400.0f; age += age < 0.3f ? 0.001f : 0.05f) {
            const float share = calc::trodden_share(0.3f, 0.9f, 180.0f, age, 0.7f);
            jump = std::max(jump, std::abs(share - last));
            if (age > 0.16f) rises = std::max(rises, share - last);
            last = share;
        }
        check(jump < 0.02f && rises <= 0.0f, "grass goes down and rises smoothly");
        check(calc::trodden_share(0.0f, 1.0f, 180.0f, 1.36f * 180.0f, 1.0f) < 1e-3f, "in the end it stands");

        TroddenMap map;
        check(map.empty() && map.takeChanges().empty(), "nobody has walked yet");
        double time = 100.0;
        for (uint32_t i = 0; i < 12; ++i) map.walk(seam + glm::dvec2(0.11 * (i % 2 == 0 ? 1 : -1), 0.8 * i - 4.0), 0.0f, 0.6f, time += 0.33);
        float least = 1, most = 0;
        for (double z = -3.8; z < 4.6; z += 0.1) {
            least = std::min(least, shareAt(map, seam + glm::dvec2(0.0, z), time + 1.0, &way));
            most = std::max({most, shareAt(map, seam + glm::dvec2(0.8, z), time + 1.0), shareAt(map, seam + glm::dvec2(-0.8, z), time + 1.0)});
        }
        std::printf("       lane: at least %.2f in its middle, at most %.2f 0.8 m beside it\n", least, most);
        check(least > 0.4f, "a walker leaves a lane without gaps, across the seams of the map too");
        check(most == 0.0f, "which is no wider than he is");
        check(way.y > 0.7f, "the blades lie in the direction he goes");
        const std::vector<TroddenMap::Span> changes = map.takeChanges();
        bool inside = true;
        for (const TroddenMap::Span &span: changes) inside &= span.row < TroddenMap::SIDE && span.first + span.count <= TroddenMap::SIDE && span.count > 0;
        check(!changes.empty() && inside && map.takeChanges().empty(), "changes are handed over once");

        // a jump leaves no lane
        map.walk(seam + glm::dvec2(30.0, 30.0), 0.0f, 0.6f, time);
        check(shareAt(map, seam + glm::dvec2(18.0, 17.0), time + 1.0) == 0.0f, "nor does a teleport");

        const float hare = shareAt(map, seam + glm::dvec2(30.0, 30.0), time + 1.0);
        TroddenMap wild;
        wild.press(Tread::ofAnimal({10.0, 10.0}, 1.0f, 0.4f, 0.3f, time));
        wild.press(Tread::ofAnimal({40.0, 10.0}, 1.0f, 2.7f, 0.3f, time));
        const float small = shareAt(wild, {10.1, 10.1}, time + 60.0), large = shareAt(wild, {40.1, 10.1}, time + 60.0);
        std::printf("       after a minute: hare %.2f, elephant %.2f, walker at once %.2f\n", small, large, hare);
        check(large > small + 0.2f, "the heavier, the longer it lies");

        // two hours later the row has been looked through
        for (uint32_t i = 0; i < TroddenMap::SIDE; ++i) wild.forget(time + 7200.0);
        check(wild.empty(), "old steps are forgotten");
    }

    void testRime() {
        // BiomeSimApp::sunDirection
        const auto sunAt = [](const float hour) {
            const float angle = (hour - 6.0f) / 12.0f * glm::pi<float>();
            return glm::normalize(glm::vec3(std::cos(angle), std::sin(angle) * 0.85f, 0.45f));
        };
        float leap = 0, last = calc::rime_fall(sunAt(12.0f));
        bool dry = true;
        for (float hour = 12.0f; hour < 36.0f; hour += 0.01f) {
            const float fall = calc::rime_fall(sunAt(std::fmod(hour, 24.0f)));
            leap = std::max(leap, std::abs(fall - last));
            last = fall;
            if (hour < 19.5f || hour > 33.0f) dry &= fall == 0.0f;
        }
        check(dry, "no dew by day");
        check(leap < 0.01f, "it falls and dries without a jump");
        check(calc::rime_fall(sunAt(5.0f)) > 0.99f && calc::rime_fall(sunAt(23.0f)) > 0.2f, "a night of dew is full in the morning");

        const glm::vec2 meadow = calc::rime_at(14.0f, 0.55f, 1.0f, 0.0f), cold = calc::rime_at(2.0f, 0.45f, 1.0f, 0.0f), desert = calc::rime_at(24.0f, 0.08f, 1.0f, 0.0f);
        check(meadow.x > 0.9f && meadow.y == 0.0f, "dew on a mild meadow");
        check(cold.y > 0.9f && cold.x < 0.1f, "white frost in the cold");
        check(desert == glm::vec2(0.0f), "nothing in the desert");
        check(calc::rime_at(14.0f, 0.55f, 1.0f, calc::rime_clouds(0.6f)) == glm::vec2(0.0f), "nor in bad weather");
        float both = 0;
        for (float t = -10.0f; t < 20.0f; t += 0.1f) both = std::max(both, std::min(calc::rime_at(t, 0.6f, 1.0f, 0.0f).x, calc::rime_at(t, 0.6f, 1.0f, 0.0f).y));
        check(both <= 0.5f, "either drops or ice");
    }
} // namespace
