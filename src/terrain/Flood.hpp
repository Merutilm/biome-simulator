//
// Created by Claude Opus 5.6 on 2027-01-01.
//

#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include "Density.hpp"

/**
 * Rivers that rise in the rain and leave their beds. The ground and the net of the streams stay as they are, only the level of the water
 * moves: FloodGround says how far, FloodField how much of it there is at the moment. The same as shaders/include/flood.glsl.
 */
namespace merutilm::biome::calc {

    /** What the greatest flood does at a place. */
    struct FloodGround {
        // m, of the river that floods the place, without the flood
        float level = 0.0f;

        // m, by which it rises; 0: no flood gets here
        float rise = 0.0f;

        // 1 .. 2 in the bed, 0 .. 1 on the land beside it: how far the water gets over the bank
        float spread = 0.0f;

        // 0 .. 1, how brown the water turns
        float mud = 0.0f;

        // m, by which the noise lifts the ground there over its base height, < 0: a hollow (ground_lift)
        float lift = 0.0f;
    };

    // m, height of the bank above the river (river_bed): a flood has to rise over it
    inline constexpr float FLOOD_BANK = 0.4f;

    // m under the ground at which its water ends at the sides, so that no edge of it hangs over the land
    inline constexpr float FLOOD_SINK = 3.0f;

    /** m by which a river of this width rises: small streams less. */
    inline float flood_rise(const float halfWidth) { return 1.7f * halfWidth / (halfWidth + 3.5f) * river_open(halfWidth); }

    /** m by which the open ground lies over its base height: where terrain_noise makes the density of the rock 0. */
    inline float ground_lift(const TerrainColumn &column, const uint32_t seed) {
        const float first = terrain_noise(column, column.height, seed) / 0.12f;
        return terrain_noise(column, column.height + first, seed) / 0.12f;
    }

    /** temperature: at sea level. The flood ends at the sea and at lakes, where the water falls, and in the cold. */
    inline FloodGround flood_ground(const TerrainColumn &column, const float temperature, const uint32_t seed) {
        const glm::vec2 xz = column.xz;
        const float height = column.height;
        const InlandWater &water = column.water;
        const WaterNearby nearby = water_nearby(xz, seed);
        const bool river = water.kind == InlandWater::RIVER && water.weight > 0.0f;
        if (nearby.channels.empty() || water.heat > 0.0f || (water.kind != InlandWater::NONE && !river)) return {};
        const glm::vec2 warp = channel_warp(xz, seed);

        // what one walks on: beside a river the noise digs hollows that lie metres below its level
        const float lift = ground_lift(column, seed), land = height + lift;

        // a lobed edge, each bank for itself
        const float lobes = 1.0f + 0.9f * gradient_noise({xz.x / 41.0f, xz.y / 41.0f, 29.5f}, seed + 173u) + 0.4f * gradient_noise({xz.x / 13.0f, xz.y / 13.0f, 30.5f}, seed + 174u);
        FloodGround sum = {.lift = lift};
        float shares = 0.0f;
        ChannelPoint nearest;
        uint32_t channel = ~0u;
        for (size_t i = 0; i <= nearby.channels.size(); ++i) {
            // behind the last piece of a channel
            const bool end = i == nearby.channels.size();
            const ChannelSegment segment = end ? ChannelSegment{} : nearby.tile->segments[nearby.channels[i]];
            if ((end || segment.channel != channel) && nearest.t < 1e8f) {
                // a large river dams up the small one that joins it
                const float beside = std::max(nearest.t - nearest.halfWidth, 0.0f);
                const float share = nearest.halfWidth * nearest.halfWidth * std::exp(-beside / 5.0f);
                const float calm = glm::smoothstep(0.0f, 2.5f, nearest.level);

                // no step between the pieces above and below a waterfall
                const float even = glm::smoothstep(30.0f, 140.0f, std::abs(nearest.lip));
                shares += share;
                sum.level += share * nearest.level;
                sum.rise += share * calm * even * flood_rise(nearest.halfWidth);
                sum.mud += share * calm * glm::smoothstep(0.3f, 4.0f, nearest.halfWidth);

                // over the bank onto land that hardly falls away behind it
                const float reach = (12.0f + 2.2f * nearest.halfWidth) * std::max(lobes, 0.3f);
                const float low = glm::mix(1.0f, 1.0f - glm::smoothstep(0.8f, 2.5f, nearest.level - land), glm::smoothstep(0.0f, 4.0f, beside));
                const float over = (1.0f - glm::smoothstep(0.35f * reach, reach, beside)) * low;
                sum.spread = std::max(sum.spread, over + 1.0f - glm::smoothstep(0.0f, 3.0f, nearest.t - nearest.halfWidth));
                nearest = {};
            }
            if (!end) {
                const ChannelPoint here = nearest_on(segment, xz, warp);
                if (here.t < nearest.t) nearest = here;
                channel = segment.channel;
            }
        }
        if (shares < 1e-20f || (sum.spread <= 0.0f && !river)) return {};

        // the river that one sees, and without a step the nearest ones beyond its banks
        sum.level = glm::mix(sum.level / shares, water.level, glm::smoothstep(0.0f, 0.3f, water.weight));

        // frozen rivers stay as they are, and where the water is swift it runs off
        const float thawed = glm::smoothstep(-5.0f, 1.0f, temperature - 0.0065f * std::max(sum.level, 0.0f));
        float open = thawed;
        for (const uint32_t number: nearby.lakes) {
            const Lake &lake = nearby.tile->lakes[number];
            const float away = glm::distance(xz, lake.centre) / lake.radius;
            if (away < 2.6f) open = std::min(open, thawed * std::max(glm::smoothstep(1.06f, 2.0f, lake_shape(xz, lake, height, seed)), glm::smoothstep(2.0f, 2.6f, away)));
        }
        sum.rise *= open * (1.0f - 0.55f * glm::smoothstep(1.5f, 4.0f, glm::length(water.flow))) / shares;
        sum.mud *= open / shares;

        // deep below the ground nobody sees it
        return sum.level - land + sum.rise < -6.0f ? FloodGround{} : sum;
    }

    /** m of water over the ground (height + lift) of a place, < 0: none. flood: 0 .. 1, FloodField. At 0 only right in the bed: flood_begun */
    inline float flood_depth(const FloodGround &ground, const float height, const float flood) {
        const float up = ground.rise * flood, surface = ground.level - height - ground.lift + up;

        // low land behind the bank fills up from above, along its own slope
        const float film = (up - FLOOD_BANK + FLOOD_SINK) * std::min(ground.spread, 1.0f) - FLOOD_SINK;
        return glm::mix(std::min(surface, film), surface, glm::clamp(ground.spread - 1.0f, 0.0f, 1.0f));
    }

    /** 0 .. 1: with the first rain the level that the land has in dry weather turns into that of the flood. */
    inline float flood_begun(const FloodGround &ground, const float flood) { return glm::smoothstep(0.0f, 0.25f, ground.rise * flood); }

    /** 0 .. 1, whether a place counts as water, also where no river is in dry weather. depth: flood_depth */
    inline float flood_cover(const FloodGround &ground, const float depth, const float flood) {
        return glm::smoothstep(-2.5f, -1.5f, depth) * glm::smoothstep(0.0f, 0.1f, ground.rise * flood);
    }

    /** 0 .. 1, how brown the water is. */
    inline float flood_mud(const FloodGround &ground, const float flood) { return ground.mud * glm::smoothstep(0.0f, 0.5f, flood); }

    /** How high the rivers stand around the camera: FloodHistory. Between the corners of a lattice, so that the shaders get the same. */
    struct FloodField {
        static constexpr float CELL = 2048.0f;
        static constexpr int32_t SIDE = 4;

        // number of the first corner
        glm::ivec2 first = {};

        // 0 .. 1 of the greatest flood, row after row. x: now, y: the highest of the last time, whose ground is still wet
        std::array<glm::vec2, SIDE * SIDE> corners = {};

        [[nodiscard]] bool dry() const {
            return std::ranges::all_of(corners, [](const glm::vec2 &corner) { return corner.y <= 0.0f; });
        }

        [[nodiscard]] glm::vec2 at(const glm::vec2 xz) const {
            const glm::vec2 place = glm::clamp(xz / CELL - glm::vec2(first), 0.0f, static_cast<float>(SIDE - 1));
            const glm::ivec2 cell = glm::min(glm::ivec2(place), SIDE - 2);
            const glm::vec2 part = place - glm::vec2(cell);
            const auto corner = [&](const int32_t x, const int32_t z) { return corners[(cell.y + z) * SIDE + cell.x + x]; };
            return glm::mix(glm::mix(corner(0, 0), corner(1, 0), part.x), glm::mix(corner(0, 1), corner(1, 1), part.x), part.y);
        }
    };

    inline FloodGround flood_ground(const TerrainColumn &column, const uint32_t seed) {
        // mostly there is no river near
        if (water_nearby(column.xz, seed).channels.empty()) return {};
        return flood_ground(column, climate_temperature_sea(column.xz, seed), seed);
    }

    /** The water of a column with the flood: what flood.comp writes into the fields of the shaders. */
    inline InlandWater flooded_water(const TerrainColumn &column, const FloodGround &ground, const float flood) {
        InlandWater water = column.water;
        if (ground.rise * flood <= 0.0f) return water;
        const float depth = flood_depth(ground, column.height, flood);
        const float dry = water.weight > 0.0f ? water.level : column.height - FLOOD_SINK;
        water.level = glm::mix(dry, column.height + ground.lift + depth, flood_begun(ground, flood));
        water.weight = std::max(water.weight, flood_cover(ground, depth, flood));
        if (water.weight > 0.0f) water.kind = InlandWater::RIVER;
        return water;
    }

    inline InlandWater flooded_water(const TerrainColumn &column, const FloodField &field, const uint32_t seed) {
        const float flood = field.at(column.xz).x;
        return flood > 0.0f ? flooded_water(column, flood_ground(column, seed), flood) : column.water;
    }
} // namespace merutilm::biome::calc
