//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "TroddenMap.hpp"

#include <algorithm>
#include <cmath>

namespace merutilm::biome {

    namespace {
        constexpr float TURN = 6.2831853f;
        constexpr double STAMPS_PER_SECOND = 50.0;
        constexpr uint32_t STAMP_MASK = 0xFFFFFu;

        // s, a foot needs so long to come down
        constexpr float DOWN = 0.15f;

        // m beyond the radius of a foot where the blades still give way
        constexpr float EDGE = 0.2f;

        uint32_t share6(const float share) { return static_cast<uint32_t>(std::clamp(share, 0.0f, 1.0f) * 63.0f + 0.5f); }

        uint32_t packWay(const glm::vec2 way, const uint32_t steps) {
            const float turn = std::atan2(way.x, way.y) / TURN;
            return static_cast<uint32_t>((turn - std::floor(turn)) * static_cast<float>(steps)) % steps;
        }

        glm::vec2 unpackWay(const uint32_t way, const uint32_t steps) {
            const float turn = (static_cast<float>(way) + 0.5f) / static_cast<float>(steps) * TURN;
            return {std::sin(turn), std::cos(turn)};
        }

        uint32_t tileOf(const glm::ivec2 texel) {
            const glm::uvec2 tile = (glm::uvec2(texel) >> 9u) & 63u;
            return tile.x | tile.y << 6u;
        }
    } // namespace

    Tread Tread::ofWalker(const glm::dvec2 from, const glm::dvec2 to, const float yaw, const float strength, const double time) {
        return {.from = from, .to = to, .yaw = yaw, .radius = 0.24f, .depth = 0.85f + 0.15f * strength, .legs = 0.9f, .duration = 180.0f, .time = time};
    }

    Tread Tread::ofAnimal(const glm::dvec2 at, const float yaw, const float size, const float force, const double time) {
        const glm::dvec2 forward = {std::sin(yaw), std::cos(yaw)};

        // a hare 0.4, a deer 1, an elephant 2.7
        const double behind = 0.2 + 0.5 * size;
        return {.from = at - forward * behind,
                .to = at,
                .yaw = yaw,
                .radius = std::clamp(0.14f + 0.09f * size, 0.18f, 0.40f),
                .depth = std::clamp(0.45f + 0.45f * size, 0.5f, 1.0f) * (0.75f + 0.25f * force),
                .legs = 0.7f,
                .duration = std::clamp(90.0f + 220.0f * (size - 0.4f), 90.0f, 600.0f),
                .time = time};
    }

    namespace calc {

        float trodden_share(const float before, const float depth, const float duration, const float age, const float dice) {
            if (age < DOWN) return glm::mix(before, depth, glm::smoothstep(0.0f, DOWN, age));
            const float stands = duration * (0.65f + 0.7f * dice);
            return depth * (0.30f * std::exp(-(age - DOWN) / 9.0f) + 0.70f * (1.0f - glm::smoothstep(0.2f * stands, stands, age)));
        }

        float press_weight(const Tread &tread, const glm::dvec2 p, glm::vec2 &toward) {
            const auto weightAt = [&](const double d) {
                return 1.0f - glm::smoothstep(0.8f * tread.radius, tread.radius + EDGE, static_cast<float>(d));
            };
            const glm::dvec2 way = tread.to - tread.from;
            const double length2 = glm::dot(way, way);
            const double along = length2 > 0.0 ? std::clamp(glm::dot(p - tread.from, way) / length2, 0.0, 1.0) : 1.0;
            const glm::vec2 beside = p - (tread.from + way * along);
            const float weight = std::max(weightAt(glm::distance(p, tread.to)), tread.legs * weightAt(glm::length(beside)));

            // forward, and out of the way
            const glm::vec2 forward = {std::sin(tread.yaw), std::cos(tread.yaw)};
            toward = glm::normalize(0.7f * forward + 0.8f * beside / std::max(glm::length(beside), tread.radius));
            return weight;
        }

        Press pack_press(const glm::ivec2 texel, const double time, const glm::vec2 toward, const float depth, const glm::vec2 toward_before,
                         const float before, const float duration) {
            const auto stamp = static_cast<uint32_t>(static_cast<int64_t>(std::floor(time * STAMPS_PER_SECOND))) & STAMP_MASK;
            const uint32_t rise = static_cast<uint32_t>(std::clamp((duration - 60.0f) / 10.0f, 0.0f, 63.0f) + 0.5f);
            return {.place = stamp | tileOf(texel) << 20u,
                    .form = packWay(toward, 256) | share6(depth) << 8u | packWay(toward_before, 64) << 14u | share6(before) << 20u | std::min(rise, 63u) << 26u};
        }

        float press_age(const Press &press, const double time) {
            const double now = time * STAMPS_PER_SECOND, whole = std::floor(now);
            const uint32_t since = (static_cast<uint32_t>(static_cast<int64_t>(whole)) - press.place) & STAMP_MASK;
            return static_cast<float>((static_cast<double>(since) + now - whole) / STAMPS_PER_SECOND);
        }

        float press_share(const Press &press, const glm::ivec2 texel, const double time, const float dice, glm::vec2 &toward) {
            const float depth = static_cast<float>((press.form >> 8u) & 63u) / 63.0f, before = static_cast<float>((press.form >> 20u) & 63u) / 63.0f;
            const float age = press_age(press, time);
            toward = unpackWay(press.form & 255u, 256);
            if (depth <= 0.0f || press.place >> 20u != tileOf(texel) || age > TroddenMap::FORGOTTEN) return 0.0f;
            return trodden_share(before, depth, 60.0f + 10.0f * static_cast<float>(press.form >> 26u), age, dice);
        }
    } // namespace calc

    void TroddenMap::press(const Tread &tread) {
        const double reach = static_cast<double>(tread.radius + EDGE);
        const glm::ivec2 low = glm::ivec2(glm::floor((glm::min(tread.from, tread.to) - reach) / TEXEL));
        const glm::ivec2 high = glm::ivec2(glm::floor((glm::max(tread.from, tread.to) + reach) / TEXEL));
        for (int32_t z = low.y; z <= high.y; ++z) {
            for (int32_t x = low.x; x <= high.x; ++x) {
                glm::vec2 toward, lies;
                const float depth = tread.depth * calc::press_weight(tread, (glm::dvec2(x, z) + 0.5) * TEXEL, toward);
                const uint32_t column = static_cast<uint32_t>(x) & (SIDE - 1), line = static_cast<uint32_t>(z) & (SIDE - 1);
                const float before = calc::press_share(row(line)[column], {x, z}, tread.time, 0.5f, lies);

                // a blade that lies deeper already is not trodden again by the edge of a foot
                if (depth > 0.05f && depth > 0.8f * before) {
                    set(column, line, calc::pack_press({x, z}, tread.time, toward, std::max(before, depth), lies, before, tread.duration));
                }
            }
        }
    }

    void TroddenMap::walk(const glm::dvec2 at, const float yaw, const float strength, const double time) {
        // m, farther apart are the steps of somebody who jumped or came by teleport
        constexpr double STRIDE = 2.5;
        const bool goesOn = lastStep && glm::distance(*lastStep, at) < STRIDE;
        press(Tread::ofWalker(goesOn ? *lastStep : at, at, yaw, strength, time));
        lastStep = at;
    }

    void TroddenMap::forget(const double time) {
        const uint32_t z = oldRow;
        oldRow = (oldRow + 1) % SIDE;
        if (empty()) return;
        for (uint32_t x = 0; x < SIDE; ++x) {
            const Press &old = row(z)[x];
            if (old.form != 0 && calc::press_age(old, time) > FORGOTTEN) set(x, z, {});
        }
    }

    std::vector<TroddenMap::Span> TroddenMap::takeChanges() {
        std::vector<Span> spans;
        for (uint32_t z = 0; z < SIDE; ++z) {
            glm::uvec2 &span = changed[z];
            if (span.x < span.y) spans.push_back({.row = z, .first = span.x, .count = span.y - span.x});
            span = {SIDE, 0};
        }
        return spans;
    }

    void TroddenMap::set(const uint32_t x, const uint32_t z, const Press &press) {
        Press &there = texels[static_cast<size_t>(z) * SIDE + x];
        used += (press.form != 0 ? 1u : 0u) - (there.form != 0 ? 1u : 0u);
        there = press;
        changed[z] = {std::min(changed[z].x, x), std::max(changed[z].y, x + 1)};
    }
} // namespace merutilm::biome
