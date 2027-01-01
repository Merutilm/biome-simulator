//
// Created by Claude Opus 5.6 on 2027-01-01.
//
// The waves at the shore: their speed and clock, how far they run up the beach, how long it stays wet.

#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include "terrain/Breakers.hpp"

namespace {
    /** m/s of the crests of calc::shore_waves over water of this depth, on a shore that rises by 6 %. */
    float crestSpeed(const float depth, const float sea) {
        // the crest is where the number of the waves is whole: on its way the clock and the depth make up for each other
        constexpr float RISES = 0.06f, STEP = 0.5f;
        const float later = (calc::shore_waves(0.0f, depth + STEP, 0.0f, sea) - calc::shore_waves(0.0f, depth - STEP, 0.0f, sea)) / (2.0f * STEP);
        return 1.0f / (calc::shore_period(sea) * later * RISES);
    }

    /** High breakers are faster and come after longer pauses, and no crest races or runs back while the sea grows or calms down. */
    void testBreakers() {
        const float ratio = crestSpeed(3.0f, 1.0f) / crestSpeed(3.0f, 0.0f);
        check(calc::shore_period(0.0f) == 7.5f && calc::shore_period(1.0f) == 13.0f, "breakers every 7.5 s in calm weather, every 13 s in a storm");
        check(ratio > 1.4f && ratio < 1.6f && crestSpeed(8.0f, 0.5f) > crestSpeed(2.0f, 0.5f), "high breakers are faster, and deep water carries them faster");
        for (const float sea: {0.0f, 1.0f}) {
            const float expected = std::sqrt(9.81f * (3.0f + calc::shore_lift(sea)));
            std::printf("       sea %.0f: %.1f m/s over 3 m of water, %.1f m/s expected\n", sea, crestSpeed(3.0f, sea), expected);
            check(std::abs(crestSpeed(3.0f, sea) / expected - 1.0f) < 0.02f, "as fast as their height and the depth make them");
        }

        check(calc::shore_thaw(-8.0f) == 0.0f && calc::shore_thaw(-6.0f) > 0.2f && calc::shore_thaw(-4.0f) == 1.0f, "no waves at a shore where the sea is frozen");

        // over some hours, from calm to storm and back
        constexpr double STEP = 0.1;
        Breakers breakers;
        double time = 5000.0;
        float sea = 0.0f;
        breakers.update(time, sea, true);
        float least = 1e9f, most = 0.0f;
        bool wraps = false;
        for (uint32_t i = 0; i < 200000; ++i) {
            const float depth = static_cast<float>(i % 12), before = calc::shore_waves(0.1f, depth, breakers.getClock(), sea), last = breakers.getClock();
            time += STEP;
            sea = glm::clamp(0.5f + static_cast<float>(std::sin(time / 130.0)), 0.0f, 1.0f);
            breakers.update(time, sea, true);
            const bool wrapped = breakers.getClock() < last;
            wraps |= wrapped;
            const float came = calc::shore_waves(0.1f, depth, breakers.getClock(), sea) - before + (wrapped ? calc::SHORE_WAVES : 0.0f);
            least = std::min(least, came / static_cast<float>(STEP));
            most = std::max(most, came / static_cast<float>(STEP));
        }
        std::printf("       %.3f to %.3f breakers per second while the sea changes\n", least, most);
        check(least > 0.045f && most < 0.18f, "no crest races or runs back while the sea changes");
        check(wraps && breakers.getClock() >= 0.0f && breakers.getClock() < calc::SHORE_WAVES, "the clock of the breakers begins again");
    }

    /** In a storm the water runs up to about 3 m above the sea, in calm weather 0.4 m, each time to another height, and back to the sea. */
    void testRunUp() {
        for (const float sea: {0.0f, 1.0f}) {
            float highest = 0.0f, lowest = 1e9f, sum = 0.0f, stays = 0.0f, upward = 0.0f, downward = 0.0f;
            constexpr uint32_t WAVES = 4000, STEPS = 50;
            for (uint32_t i = 0; i < WAVES; ++i) {
                const glm::vec2 xz = {37.0f * static_cast<float>(i % 61), 23.0f * static_cast<float>(i % 53)};
                const float set = calc::shore_set(xz, 5.0f * static_cast<float>(i)), first = static_cast<float>(i % 1000) - 0.5f * calc::shore_front(sea);
                float before = 0.0f;
                for (uint32_t k = 0; k < STEPS; ++k) {
                    const calc::ShoreSheet sheet = calc::shore_sheet(xz, first + (static_cast<float>(k) + 0.01f) / STEPS, set, 0.0f, sea);
                    upward += sheet.line > before ? 1.0f : 0.0f;
                    downward += sheet.line < before ? 1.0f : 0.0f;
                    before = sheet.line;
                    if (k == 0 || k + 1 == STEPS) stays = std::max(stays, sheet.line);
                    if (k == STEPS / 2) sum += sheet.top;
                    if (k == STEPS / 2) highest = std::max(highest, sheet.top);
                    if (k == STEPS / 2) lowest = std::min(lowest, sheet.top);
                }
            }
            std::printf("       sea %.0f: %.2f to %.2f m, %.2f m on average\n", sea, lowest, highest, sum / WAVES);
            check(highest < 1.3f * calc::shore_reach(sea) && highest > 0.95f * calc::shore_reach(sea) && lowest < 0.5f * highest, "every wave runs up to another height");
            check(stays < 0.1f * calc::shore_reach(sea), "a wave begins and ends at the sea");
            check(downward > 1.4f * upward, "the water flows back slower than it came");
        }
        const calc::ShoreSheet full = {.line = 3.0f, .top = 3.0f, .back = 0.0f, .gone = 0.0f}, film = {.line = 2.0f, .top = 3.0f, .back = 1.0f, .gone = 0.5f};
        check(calc::shore_sheet_depth(full, 3.5f) < 0.0f && calc::shore_sheet_depth(full, 0.0f) < 1.3f && calc::shore_sheet_depth(film, 1.0f) < 0.1f, "the sheet is thin, a film on the way back");
    }

    /** What a storm has wet stays so for some minutes, and on low ground behind a dune no wave arrives. */
    void testWetBeach() {
        Breakers breakers;
        double time = 100.0;
        for (uint32_t i = 0; i < 100; ++i) breakers.update(time += 0.1, 1.0f, true);
        check(breakers.getTrace() == glm::vec3(3.0f, 3.0f, 1.0f), "in a storm the whole reach is wet");
        float seconds = 0.0f, last = 1.0f;
        bool falls = true;
        while (breakers.getTrace().y > 1.0f && seconds < 3000.0f) {
            breakers.update(time += 0.1, std::max(1.0f - seconds / 50.0f, 0.0f), true);
            falls &= breakers.getTrace().z <= last || breakers.getTrace().y < 1.0f;
            last = breakers.getTrace().z;
            seconds += 0.1f;
        }
        check(falls && seconds > 90.0f && seconds < 400.0f, "after it the beach dries within some minutes");

        // from a storm to a calm coast far away
        for (uint32_t i = 0; i < 100; ++i) breakers.update(time += 0.1, 1.0f, true);
        breakers.leave();
        breakers.update(time += 0.1, 0.0f, true);
        check(breakers.getTrace().y == calc::shore_reach(0.0f), "the wet beach does not travel with the camera");

        constexpr uint32_t SEED = 1337;
        uint32_t reached = 0, sheltered = 0;
        bool above = true;
        for (int32_t i = 0; i < 400; ++i) {
            const glm::vec2 xz = glm::vec2(-71704.7f, -50008.3f) + 6.0f * glm::vec2(i % 20 - 10, i / 20 - 10);
            const float ground = calc::surface_height(calc::terrain_column(xz, SEED), SEED);
            if (ground <= 0.0f || ground > 2.5f) continue;
            const float climb = calc::shore_climb(xz, ground, SEED);
            above &= climb >= ground;
            (climb < 3.0f ? reached : sheltered) += 1;
        }
        std::printf("       %u low places that a storm reaches, %u behind a ridge\n", reached, sheltered);
        check(above && reached > 20 && sheltered > 5, "waves reach the beach, not the hollows behind it");

        // where the edge of the water had corners like torn paper: the climb changes along the sand as evenly as the sand itself
        float most = 0.0f;
        for (const auto &[seed, middle]: {std::pair{SEED, glm::vec2(-71714.0f, -50047.5f)}, std::pair{7u, glm::vec2(42136.1f, -114801.1f)}}) {
            constexpr uint32_t SIDE = 12;
            std::array<glm::vec2, SIDE * SIDE> known = {};
            for (uint32_t i = 0; i < SIDE * SIDE; ++i) {
                const glm::vec2 xz = middle + 0.25f * (glm::vec2(i % SIDE, i / SIDE) - 0.5f * SIDE);
                const float ground = calc::surface_height(calc::terrain_column(xz, seed), seed);
                known[i] = {ground, calc::shore_climb(xz, ground, seed)};
                const auto jump = [&](const glm::vec2 other) { return std::abs(known[i].y - other.y) - std::abs(known[i].x - other.x); };
                if (i % SIDE > 0) most = std::max(most, jump(known[i - 1]));
                if (i >= SIDE) most = std::max(most, jump(known[i - SIDE]));
            }
        }
        std::printf("       %.2f m more than the ground over 0.25 m at most\n", most);
        check(most < 0.1f, "the edge of the water has no corners");
    }

    /** No sand, litter or grass lies in heaps where the breakers of a storm run up the beach. */
    void testHeapsAtSea() {
        constexpr uint32_t SEED = 42;
        uint32_t lower = 0, higher = 0;
        for (const glm::ivec2 middle: {glm::ivec2(651, -1214), glm::ivec2(-457, 1283)}) {
            for (int32_t k = 0; k < 9; ++k) {
                for (const GroundThing &thing: placeGroundThings(SEED, middle + glm::ivec2(k % 3 - 1, k / 3 - 1))) {
                    if (thing.part == GroundPart::MOUND && thing.material != MaterialLayer::SNOW) (thing.position.y < calc::shore_reach(1.0f) ? lower : higher) += 1;
                }
            }
        }
        std::printf("       %u heaps, %u within the reach of the waves\n", lower + higher, lower);
        check(lower == 0 && higher > 20, "no heaps where the waves of a storm run up the beach");
    }
} // namespace
