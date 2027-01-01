//
// Created by Claude Opus 5.6 on 2027-01-01.
//

#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include "Density.hpp"

/** The waves at the shore as water_waves.glsl draws them: how fast they are, how high they rise and how far they run up the beach. */
namespace merutilm::biome::calc {

    // the clock of the breakers begins again after so many of them: SHORE_WAVES
    inline constexpr float SHORE_WAVES = 1024.0f;

    // share of its period in which a breaker runs up the beach, and when it has flown back: SHORE_UP, SHORE_BACK
    inline constexpr float SHORE_UP = 0.34f;
    inline constexpr float SHORE_BACK = 0.96f;

    /** s between two breakers. sea: WeatherCycle::getSea */
    inline float shore_period(const float sea) { return 7.5f + 5.5f * sea; }

    /** m that the breakers add to the depth of the water under them: the higher they are, the faster they run. */
    inline float shore_lift(const float sea) { return 2.3f + 6.6f * sea; }

    /** m above the sea that the highest breakers reach on a flat beach. */
    inline constexpr float shore_reach(const float sea) { return 0.4f + 2.6f * sea; }

    /** Share of the waves that frost leaves at a shore, none where the sea freezes: shoreThaw. temperature: of the air at the level of the sea */
    inline float shore_thaw(const float temperature) { return glm::smoothstep(-7.0f, -5.0f, temperature); }

    /** Breakers that have come to a place, a whole number when one arrives. shift: shore_shift, depth: of the still water, < 0 on the beach */
    inline float shore_waves(const float shift, const float depth, const float clock, const float sea) {
        // s by which they come later over a bottom that lies 1 m higher, at the edge of the water, on a shore that rises by 6 %
        const float lift = shore_lift(sea), delay = 5.32f / std::sqrt(lift);
        const float arrival = depth > 0.0f ? 10.64f * (std::sqrt(depth + lift) - std::sqrt(lift)) : 0.43f * delay * depth;
        return clock + arrival / shore_period(sea) + shift;
    }

    /** Periods by which the crests come later or earlier along the shore: shoreShift. */
    inline float shore_shift(const glm::vec2 xz) {
        return 0.28f * gradient_noise({xz.x / 55.0f, xz.y / 55.0f, 1.5f}, 90u) + 0.08f * gradient_noise({xz.x / 9.0f, xz.y / 9.0f, 2.5f}, 91u);
    }

    /** How high the waves of the moment are at a place, about 0.3 .. 1.4: shoreSet. */
    inline float shore_set(const glm::vec2 xz, const float t) { return 0.85f + 0.75f * gradient_noise({xz.x / 160.0f, xz.y / 160.0f, t / 23.0f}, 92u); }

    /** Share of its period that the front of a breaker takes. */
    inline float shore_front(const float sea) { return 0.11f + 0.04f * sea; }

    /** The water that a breaker sends up the beach: ShoreSheet. */
    struct ShoreSheet {
        // m above the sea, where its edge is now and where it turns
        float line;
        float top;

        // 0 .. 1, running up .. flowing back, and how much of the way back is done
        float back;
        float gone;
    };

    /** waves: shore_waves, set: shore_set, depth: of the still water over the base height, < 0 on the beach */
    inline ShoreSheet shore_sheet(const glm::vec2 xz, const float waves, const float set, const float depth, const float sea) {
        const float running = waves + 0.5f * shore_front(sea), number = glm::mod(std::floor(running), SHORE_WAVES), s = running - std::floor(running);
        const float dice = gradient_noise({xz.x / 34.0f, xz.y / 34.0f, 0.618f * number}, 93u), lobes = gradient_noise({xz.x / 4.5f, xz.y / 4.5f, 0.618f * number}, 94u);
        ShoreSheet sheet{};
        sheet.top = shore_reach(sea) * glm::clamp(0.08f + 0.62f * set + 0.55f * dice, 0.25f, 1.0f) * (1.0f + 0.22f * lobes);

        // on a bank off the shore the water runs off to all sides
        sheet.top *= 1.0f - 0.7f * glm::smoothstep(1.5f, 4.0f, depth);
        const float before = 1.0f - std::min(s / SHORE_UP, 1.0f);
        sheet.gone = glm::clamp((s - SHORE_UP) / (SHORE_BACK - SHORE_UP), 0.0f, 1.0f);
        sheet.line = sheet.top * (1.0f - before * before) * (1.0f - std::pow(sheet.gone, 1.6f));
        sheet.back = glm::smoothstep(0.2f, 0.6f, s);
        return sheet;
    }

    /**
     * m above the sea that a wave has to climb to get to a place: over the lowest ridge before it, and the way takes some of its force.
     * 99: no sea near it. ground: surface_height there, > 0. Takes some milliseconds, shoreClimb
     */
    inline float shore_climb(const glm::vec2 xz, const float ground, const uint32_t seed) {
        // m, a little lower than the best way where several are about as good: the least alone jumps from one to the other
        constexpr float SOFT = 0.1f;
        constexpr uint32_t RAYS = 24;
        float sum = 0.0f, least = 99.0f;
        for (uint32_t k = 0; k < RAYS; ++k) {
            const float angle = 6.2831853f * static_cast<float>(k) / static_cast<float>(RAYS);
            const glm::vec2 way = {std::cos(angle), std::sin(angle)};
            float top = ground, before = ground, away = 0.0f;
            for (float r = 1.0f; r < 35.0f && top + 0.05f * away < std::min(least + 0.7f, 6.0f); r = 1.25f * r + 1.0f) {
                const float there = surface_height(terrain_column(xz + r * way, seed), seed);
                top = std::max(top, there);

                // to the edge of the water, or to the lowest ground if there is none
                const float length = there >= 0.0f ? r : glm::mix(away, r, before / std::max(before - there, 0.001f));

                // a wall is no beach: there the water splashes and falls back. Through a flat trough only some of the water gets, over dry ground little
                const float shoal = std::max(there + 0.3f, 0.0f);
                const float cost = top * (1.0f + 0.8f * glm::smoothstep(0.7f, 1.6f, top / std::max(length, 0.5f))) + 0.05f * length +
                                   (there > 0.0f ? 0.6f + 4.0f * there : 6.7f * shoal * shoal);
                sum += std::exp(-cost / SOFT);
                least = std::min(least, cost);
                before = std::max(there, 0.0f);
                away = r;
            }
        }
        return sum > 0.0f ? std::max(-SOFT * std::log(sum), ground) : 99.0f;
    }

    /** m of water over ground that a wave reaches when it climbs so high (shoreClimb), <= 0: dry. */
    inline float shore_sheet_depth(const ShoreSheet &sheet, const float climb) {
        const float over = sheet.line - climb;
        if (over <= 0.0f) return over;
        return glm::mix(0.2f, 0.05f, sheet.back) * over + glm::mix(0.05f + 0.05f * sheet.top, 0.012f, sheet.back) * (1.0f - std::exp(-over / 0.06f));
    }

    /**
     * m, the water of the breakers over the still sea: shoreWave without the limits of its grid.
     * depth: of the still water over the base height, ground: m above the sea, the real one, climb: shoreClimb of the ground, t: scene time
     */
    inline float shore_height(const glm::vec2 xz, const float depth, const float ground, const float climb, const float t, const float clock, const float sea) {
        const float set = shore_set(xz, t), waves = shore_waves(shore_shift(xz), depth, clock, sea), psi = waves - std::floor(waves);
        const ShoreSheet sheet = shore_sheet(xz, waves, set, depth, sea);
        const float land = std::max(ground, 0.0f), bottom = std::max(-ground, 0.0f), sheetHeight = land + shore_sheet_depth(sheet, climb);
        const float swell = set * (1.0f + 5.0f * sea) * (1.0f - glm::smoothstep(2.5f + 6.0f * sea, 11.0f + 9.0f * sea, depth));
        const float edge = 1.0f - glm::smoothstep(0.0f, 2.5f, bottom);
        const float highest = 0.8f * bottom + (0.4f + 1.4f * sea) * (0.35f + 0.8f * set) * (1.0f - 0.53f * edge);
        const float breaking = glm::smoothstep(0.6f, 1.0f, swell / std::max(highest, 0.05f));
        const float front = glm::mix(0.40f, shore_front(sea), breaking);
        const float profile = std::max(glm::smoothstep(1.0f - front, 1.0f, psi), std::exp(-4.5f * psi));

        // nor does a sheet stand on a bank under water
        const float beach = edge * (1.0f - glm::smoothstep(1.0f, 3.0f, depth) * glm::smoothstep(0.0f, 0.6f, bottom));
        return glm::mix(std::min(swell, highest) * (profile - 0.25f), sheetHeight, beach);
    }
} // namespace merutilm::biome::calc

namespace merutilm::biome {

    /**
     * The clock of the breakers, which runs slower the longer their period is, and how far they have wet the beach. Frame by frame:
     * a period that changes with the sea would make the phase of the whole time since the start jump.
     */
    class Breakers {
        bool started = false;
        double last = 0;
        double clock = 0;

        // m above the sea that the waves wet now and then
        float reach = 0;

        // m, the same of the storm before that, and how damp it still is there, 0 .. 1
        float line = 0;
        float damp = 0;

    public:
        [[nodiscard]] float getClock() const { return static_cast<float>(clock); }

        /** For the shaders: reach, line, damp, see ShoreTrace in near_water.glsl. */
        [[nodiscard]] glm::vec3 getTrace() const { return {reach, line, damp}; }

        /** s until ground that the sea has left is dry, drying in near_water.comp is about that. */
        static float drying(const bool sunny) { return sunny ? 160.0f : 320.0f; }

        /** The camera is on another coast: what the waves have wet lies far away. */
        void leave() { damp = 0.0f; }

        /** time: scene time (s), sea: WeatherCycle::getSea, thaw: calc::shore_thaw at the camera */
        void update(const double time, const float sea, const bool sunny, const float thaw = 1.0f) {
            // s, more at once is another time of the world: nobody has seen the waves before it
            constexpr double JUMPED = 30.0;
            const double dt = time - last;
            last = time;
            clock = std::fmod(clock + (started ? dt : time) / calc::shore_period(sea), static_cast<double>(calc::SHORE_WAVES));
            if (clock < 0.0) clock += calc::SHORE_WAVES;
            reach = thaw * calc::shore_reach(sea);
            damp = started && std::abs(dt) < JUMPED ? damp - static_cast<float>(std::max(dt, 0.0)) / drying(sunny) : 0.0f;
            if (reach >= line || damp <= 0.0f) {
                line = reach;
                damp = 1.0f;
            }
            started = true;
        }
    };
} // namespace merutilm::biome
