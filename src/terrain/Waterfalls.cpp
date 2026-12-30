//
// Created by Claude Opus 5.6 on 2026-12-27.
// Modified by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "Waterfalls.hpp"
#include "Density.hpp"
#include <algorithm>
#include <cstdint>

namespace merutilm::biome {

    namespace {
        // m, lower ones are only rapids
        constexpr float LOWEST = 4.0f;

        /** The place in the world whose point of the winding channel is at. */
        glm::vec2 unwarp(const glm::vec2 at, const uint32_t seed) {
            glm::vec2 xz = at;
            for (uint32_t i = 0; i < 6; ++i) xz = at - calc::channel_warp(xz, seed);
            return xz;
        }

        /** The fall at a point of the lip, if there is a river with water that falls far enough. */
        std::optional<Waterfall> fallAt(const uint32_t seed, const calc::ChannelLip &place) {

            // m to either side; another stream may run beside it
            const float widest = 1.3f * place.halfWidth + 1.5f;

            // m, about the largest lip_shift
            constexpr float WOBBLE = 8.0f;
            const auto columnAt = [seed](const glm::vec2 xz) { return calc::terrain_column(xz, seed); };
            glm::vec2 lip = unwarp(place.xz, seed);

            // the lip is not straight; m, farther away lies the wall of something else
            constexpr float NEARBY = 30.0f;
            for (uint32_t i = 0; i < 2; ++i) {
                const calc::Cliff cliff = columnAt(lip).cliff;
                if (cliff.fall && std::abs(cliff.line.distance) < NEARBY) lip -= place.upstream * cliff.line.distance;
            }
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

            // m, fine enough for the narrowest streams
            const float step = glm::clamp(place.halfWidth / 16.0f, 0.25f, 1.0f);
            float left = 0, right = 0;
            while (right < widest && wet(right + step)) right += step;
            while (left < widest && wet(-left - step)) left += step;
            fall.lip += across * (0.5f * (right - left));
            fall.halfWidth = 0.5f * (left + right);

            // falling_water.vert moves every point of the lip by lip_shift: without the one of the middle
            fall.lip += upstream * calc::lip_shift(fall.lip, seed);
            return fall.drop() >= LOWEST && fall.halfWidth > 0.5f ? std::optional(fall) : std::nullopt;
        }
    } // namespace

    std::vector<Waterfall> waterfallsNear(const uint32_t seed, const glm::vec2 centre, const float radius) {
        std::vector<Waterfall> out;

        // m a channel may lie beside its place in the net, and m from the tile it starts in
        constexpr float WARP = 40.0f, LENGTH = 2.0f * calc::NODE_SPACING;
        const glm::ivec2 from = glm::ivec2(glm::floor((centre - radius - LENGTH) / calc::WATER_TILE));
        const glm::ivec2 to = glm::ivec2(glm::floor((centre + radius + LENGTH) / calc::WATER_TILE));
        for (int32_t z = from.y; z <= to.y; ++z) {
            for (int32_t x = from.x; x <= to.x; ++x) {
                for (const calc::ChannelLip &lip: calc::water_tile({x, z}, seed).lips) {
                    const bool here = lip.upper - lip.lower >= LOWEST && glm::distance(lip.xz, centre) < radius + WARP;
                    const auto fall = here ? fallAt(seed, lip) : std::nullopt;
                    if (fall) out.push_back(*fall);
                }
            }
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
