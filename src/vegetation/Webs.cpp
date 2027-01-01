//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "Webs.hpp"

#include <algorithm>
#include <cmath>
#include "terrain/Density.hpp"

namespace merutilm::biome {

    namespace {
        constexpr float TWO_PI = 6.2831853f;

        // of 1024 shrubs, frames and lintels
        constexpr uint32_t IN_SHRUBS = 41;
        constexpr uint32_t IN_FRAMES = 154;
        constexpr uint32_t UNDER_LINTELS = 307;

        // 0 .. 1, the which-th number of a die
        float part(const uint32_t dice, const int32_t which) {
            return static_cast<float>(calc::hash_lattice({static_cast<int32_t>(dice), which, 11}, 940u + 109u) & 1023u) / 1023.0f;
        }

        // yaw turns +z toward (sin, 0, cos), as in the matrices of the instances
        glm::vec3 turned(const float yaw, const glm::vec3 &v) {
            const float c = std::cos(yaw), s = std::sin(yaw);
            return {c * v.x + s * v.z, v.y, -s * v.x + c * v.z};
        }
    } // namespace

    bool carriesWeb(const WebShrub &shrub, const uint32_t dice) {
        // nothing to hold on to in the smallest ones
        return (dice & 1023u) < IN_SHRUBS && shrub.height * shrub.scale * shrub.stretch >= 0.7f && shrub.radius * shrub.scale >= 0.35f;
    }

    std::optional<Web> webInShrub(const WebShrub &shrub, const std::vector<NearCards::Card> &leaves, const uint32_t dice) {
        if (!carriesWeb(shrub, dice)) return std::nullopt;
        constexpr int32_t TRIES = 32;
        constexpr size_t HOLDS = 5, FEWEST = 3;

        // in radii of the spiral: nearer leaves would be in the web; rad: a thread leans no farther aside
        constexpr float SHORTEST = 1.45f, LONGEST = 5.0f, LEANS = 0.55f;
        const float height = shrub.height * shrub.scale * shrub.stretch, radius = shrub.radius * shrub.scale;
        const float size = std::min(0.13f + 0.10f * part(dice, 1), 0.33f * radius + 0.02f);
        std::optional<Web> best;
        size_t most = FEWEST - 1;
        for (int32_t i = 0; i < TRIES && most < HOLDS; ++i) {
            const int32_t own = 16 * i;
            const float angle = shrub.yaw + TWO_PI * part(dice, own);
            const glm::vec3 out = {std::sin(angle), 0, std::cos(angle)};

            // between the ends of two boughs, hardly ever quite upright
            const float lean = 0.30f * (part(dice, own + 2) - 0.4f), skew = 0.9f * (part(dice, own + 3) - 0.5f);
            const glm::vec3 beside = {out.z, 0, -out.x}, across = glm::normalize(beside + skew * out);
            const glm::vec3 up = glm::normalize(glm::vec3(0, 1, 0) + lean * glm::vec3(-across.z, 0, across.x)), through = glm::cross(across, up);

            // where nothing holds it far outside, it is deeper between the boughs
            const float deep = 0.74f - 0.34f * static_cast<float>(i) / static_cast<float>(TRIES);
            const glm::vec3 hub = deep * radius * out + glm::vec3(0, height * (0.38f + 0.20f * part(dice, own + 4)), 0);

            // for each thread the nearest leaf that it meets
            std::array<glm::vec2, HOLDS> ends = {};
            std::array<float, HOLDS> nearest;
            nearest.fill(LONGEST);
            for (const NearCards::Card &leaf: leaves) {
                const glm::vec3 way = turned(shrub.yaw, shrub.scale * leaf.centre * glm::vec3(1, shrub.stretch, 1)) - hub;
                if (std::abs(glm::dot(way, through)) > 0.2f * shrub.scale * leaf.length) continue;
                const glm::vec2 at = glm::vec2(glm::dot(way, across), glm::dot(way, up)) / size;
                const float far = glm::length(at), turn = std::atan2(at.y, at.x) / TWO_PI * static_cast<float>(HOLDS);
                const auto k = static_cast<size_t>(static_cast<int32_t>(std::lround(turn)) + static_cast<int32_t>(HOLDS)) % HOLDS;
                const bool meets = far > SHORTEST && far < nearest[k] && std::abs(turn - std::round(turn)) * TWO_PI / static_cast<float>(HOLDS) < LEANS;
                if (!meets) continue;
                nearest[k] = far;
                ends[k] = at;
            }
            const auto held = static_cast<size_t>(std::ranges::count_if(ends, [](const glm::vec2 &end) { return end != glm::vec2(0); }));
            if (held <= most || std::ranges::none_of(ends, [](const glm::vec2 &end) { return end.y > 0.5f; })) continue;
            most = held;
            best = Web{.at = shrub.foot + glm::dvec3(hub), .across = across, .up = up, .radius = size, .dice = part(dice, 5), .outside = true, .ends = ends};
        }
        return best;
    }

    std::optional<Web> webInFrame(const glm::dvec3 &foot, const float yaw, const uint32_t dice) {
        // m, as buildFrame has them: the inner side of a post at the top, the lower side of the cap
        constexpr float POST = 0.92f, CAP = 2.39f;
        if ((dice & 1023u) >= IN_FRAMES) return std::nullopt;
        const float size = 0.15f + 0.09f * part(dice, 1), side = part(dice, 2) < 0.5f ? -1.0f : 1.0f;

        // across the corner, its threads end at both timbers
        const float skew = 0.5f * (part(dice, 3) - 0.5f);
        return Web{.at = foot + glm::dvec3(turned(yaw, {0.04f * (part(dice, 4) - 0.5f), CAP - 1.02f * size, side * (POST - 1.02f * size)})),
                   .across = glm::normalize(turned(yaw, {skew, 0, 1})),
                   .up = {0, 1, 0},
                   .radius = size,
                   .dice = part(dice, 5),
                   .outside = false};
    }

    std::optional<Web> webUnderLintel(const glm::dvec3 &foot, const float yaw, const float gap, const uint32_t dice) {
        if ((dice & 1023u) >= UNDER_LINTELS || gap < 0.5f) return std::nullopt;
        const float size = 0.16f + 0.10f * part(dice, 1), side = part(dice, 2) < 0.5f ? -1.0f : 1.0f;
        return Web{.at = foot + glm::dvec3(turned(yaw, {side * (gap - 1.0f * size), -1.0f * size, 0.25f * (part(dice, 4) - 0.5f)})),
                   .across = glm::normalize(turned(yaw, {1, 0, 0.4f * (part(dice, 3) - 0.5f)})),
                   .up = {0, 1, 0},
                   .radius = size,
                   .dice = part(dice, 5),
                   .outside = true};
    }
} // namespace merutilm::biome
