//
// Created by Claude Opus 5.6 on 2026-12-27.
//

#include "Waterfalls.hpp"
#include "Density.hpp"
#include <algorithm>

namespace merutilm::biome {

    namespace {
        // m between the points of the search; a river passes at most half of it away from one
        constexpr float SPACING = 120.0f;

        struct LevelPoint {
            glm::vec2 xz;
            float level;
        };

        /** The point of the centre line near xz and the level of the river there, without the steps. */
        LevelPoint levelAt(const uint32_t seed, const glm::vec2 xz) {
            glm::vec2 centre = xz;
            for (int i = 0; i < 2; ++i) centre = calc::river_centre(centre, calc::river_offset(centre, seed), seed).xz;
            return {centre, calc::river_level(centre, calc::continent(centre, seed), seed)};
        }

        /** The fall at a point of the lip, if there is a river with water that falls far enough. */
        std::optional<Waterfall> fallAt(const uint32_t seed, const glm::vec2 lip) {
            constexpr float LOWEST = 6.0f, WIDEST = 90.0f;

            // m, about the largest lip_shift
            constexpr float WOBBLE = 8.0f;
            const auto columnAt = [seed](const glm::vec2 xz) { return calc::terrain_column(xz, seed); };
            const calc::TerrainColumn at = columnAt(lip);
            if (!at.cliff.fall || at.cliff.rise < LOWEST) return std::nullopt;
            const glm::vec2 upstream = at.cliff.line.inward, across = {-upstream.y, upstream.x};
            Waterfall fall = {.lip = lip, .upstream = upstream};
            const float reach = calc::fall_reach(at.cliff.rise) + 10.0f;
            fall.upper = columnAt(fall.lip + upstream * WOBBLE).water.level;
            fall.lower = columnAt(fall.lip - upstream * reach).water.level;
            const auto wet = [&](const float side) {
                const calc::TerrainColumn bank = columnAt(fall.lip + upstream * WOBBLE + across * side);
                return bank.height < bank.water.level;
            };
            float left = 0, right = 0;
            while (right < WIDEST && wet(right + 1.0f)) right += 1.0f;
            while (left < WIDEST && wet(-left - 1.0f)) left += 1.0f;
            fall.lip += across * (0.5f * (right - left));
            fall.halfWidth = 0.5f * (left + right);
            return fall.drop() >= LOWEST && fall.halfWidth > 2.0f ? std::optional(fall) : std::nullopt;
        }

        /** The falls of the piece of river next to a point of the search. */
        void collect(const uint32_t seed, const glm::vec2 xz, std::vector<Waterfall> &out) {
            const float offset = calc::river_offset(xz, seed);
            if (std::abs(offset) > SPACING) return;
            const calc::RiverPoint middle = calc::river_centre(xz, offset, seed);
            LevelPoint low = levelAt(seed, middle.xz - middle.along * (SPACING * 0.6f));
            LevelPoint high = levelAt(seed, middle.xz + middle.along * (SPACING * 0.6f));
            if (low.level > high.level) std::swap(low, high);
            const int first = std::max(static_cast<int>((low.level - 44.0f) / 32.0f), 1);
            for (int step = first; calc::river_step(step, seed) < high.level; ++step) {
                const float level = calc::river_step(step, seed);
                LevelPoint a = low, b = high;
                for (int i = 0; i < 14 && level > low.level; ++i) {
                    const LevelPoint half = levelAt(seed, 0.5f * (a.xz + b.xz));
                    (half.level < level ? a : b) = half;
                }
                const auto fall = level > low.level ? fallAt(seed, b.xz) : std::nullopt;
                const bool known = fall && std::ranges::any_of(out, [&](const Waterfall &other) { return glm::distance(other.lip, fall->lip) < 30.0f; });
                if (fall && !known) out.push_back(*fall);
            }
        }
    } // namespace

    std::vector<Waterfall> waterfallsNear(const uint32_t seed, const glm::vec2 centre, const float radius) {
        std::vector<Waterfall> out;

        // the points of the search are fixed in the world: the same falls from everywhere
        const glm::ivec2 from = glm::ivec2(glm::floor((centre - radius) / SPACING)), to = glm::ivec2(glm::ceil((centre + radius) / SPACING));
        for (int z = from.y; z <= to.y; ++z) {
            for (int x = from.x; x <= to.x; ++x) collect(seed, glm::vec2(x, z) * SPACING, out);
        }
        std::erase_if(out, [&](const Waterfall &fall) { return glm::distance(fall.lip, centre) > radius; });
        return out;
    }

    std::optional<Waterfall> nearestWaterfall(const uint32_t seed, const glm::vec2 near, const float maxDistance) {
        std::vector<Waterfall> found;
        float radius = 2000.0f;
        while (found.empty() && radius <= maxDistance) {
            found = waterfallsNear(seed, near, radius);
            radius *= 2.0f;
        }
        if (found.empty()) return std::nullopt;
        return *std::ranges::min_element(found, {}, [near](const Waterfall &fall) { return glm::distance(fall.lip, near); });
    }
} // namespace merutilm::biome
