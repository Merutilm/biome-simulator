//
// Created by Claude Opus 5.6 on 2027-01-01.
//
// Rivers that rise in the rain: how much water there is over time, and where it gets.

#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
#include "app/FloodHistory.hpp"
#include "terrain/Flood.hpp"
#include "terrain/Puddles.hpp"

namespace {
    /** A storm swells the rivers within minutes, and they sink much slower. */
    void testFloodOverTime() {
        constexpr double STORM = 1800.0;
        bool dry = true, bounded = true, smooth = true, rises = true, sinks = true;
        float before = 0;
        for (int32_t i = 0; i < 5400; ++i) {
            const float flood = FloodHistory::after(1.0f, STORM, i);
            dry &= FloodHistory::after(0.0f, STORM, i) == 0.0f;
            bounded &= flood >= 0.0f && flood <= 1.0f;
            smooth &= std::abs(flood - before) < 0.008f;
            rises &= i > static_cast<int32_t>(STORM) || flood >= before - 1e-4f;
            sinks &= i < static_cast<int32_t>(STORM) + 120 || flood <= before + 1e-4f;
            before = flood;
        }
        const auto sunk = [](const double minutes) { return FloodHistory::after(1.0f, STORM, STORM + 60.0 * minutes); };
        std::printf("       storm: %.2f after 3 min, %.2f after 10; then %.2f after 10 min, %.2f after 20; endless rain: %.2f\n", FloodHistory::after(1.0f, STORM, 180.0),
                    FloodHistory::after(1.0f, STORM, 600.0), sunk(10.0), sunk(20.0), FloodHistory::after(FloodHistory::waterOf(0.55f, 1.0f), 1e9, 3600.0));
        check(dry && bounded, "no flood without rain, never below 0 or above the greatest");
        check(smooth && rises && sinks, "a storm lets the rivers rise, and after it they sink, without a jump");
        check(FloodHistory::after(1.0f, STORM, 180.0) > 0.45f && sunk(10.0) > 0.35f && sunk(20.0) < 0.2f, "within minutes, and back within twenty");
        check(FloodHistory::after(1.0f, 1e9, 1e5) > 0.99f && FloodHistory::after(1.0f, STORM, 1e5) == 0.0f, "it ends");
    }

    /** The field around the camera: also a weather that somebody chooses comes without a jump, and who arrives from far away sees the same. */
    void testFloodField() {
        using Choice = WeatherCycle::Choice;
        constexpr uint32_t SEED = 1337;
        const glm::vec2 home = {43441.0f, 47766.0f};

        // chosen by the player
        FloodHistory chosen;
        chosen.update(1000.0, SEED, Choice::NATURAL, home);
        const glm::vec2 start = chosen.getField().at(home);
        bool smooth = true, wetter = true;
        glm::vec2 last = start;
        float highest = 0;
        for (int32_t i = 0; i < 4200; ++i) {
            chosen.update(1000.0 + i, SEED, i < 1200 ? Choice::STORM : Choice::NATURAL, home);
            const glm::vec2 now = chosen.getField().at(home);
            smooth &= glm::length(now - last) < 0.02f;
            wetter &= now.y >= now.x;
            highest = std::max(highest, now.x);
            last = now;
        }
        check(start.x < 0.05f && smooth && highest > 0.85f && last.x < 0.05f && last.y < 0.3f, "a chosen storm comes and goes without a jump");
        check(wetter, "the ground is wet as far as the water has been");

        // somebody walks over the land for an hour, somebody else arrives there
        FloodHistory walks;
        bool same = true, even = true;
        uint32_t floods = 0;
        for (const float side: {0.0f, 90000.0f, 200000.0f}) {
            glm::vec2 before = {};
            for (int32_t i = 0; i < 3600; ++i) {
                const glm::vec2 xz = home + glm::vec2(side + 2.5f * static_cast<float>(i), 1.1f * static_cast<float>(i));
                walks.update(i, SEED, Choice::CYCLE, xz);
                const glm::vec2 now = walks.getField().at(xz);
                even &= i == 0 || glm::length(now - before) < 0.02f;
                floods += now.x > 0.1f;
                before = now;
                if (i % 360 != 359) continue;
                FloodHistory arrives;
                arrives.update(i, SEED, Choice::CYCLE, xz);
                same &= glm::distance(arrives.getField().at(xz), now) < 1e-4f;
            }
        }
        std::printf("       high water for %u of 10800 s\n", floods);
        check(even, "no jump on the way");
        check(same, "a flood is the same for one who has just arrived");
    }

    /** Hollows that the noise digs beside a river: the water runs into them along the ground and does not end above them. */
    void testFloodedHollows() {
        constexpr float STEP = 2.0f;
        uint32_t hollows = 0, flooded = 0, hanging = 0, dryHanging = 0;
        float off = 0;
        for (const uint32_t seed: {1337u, 7u}) {
            const calc::WaterTile &tile = calc::water_tile({0, 0}, seed);
            for (size_t i = 0; i < tile.segments.size(); i += 5) {
                const calc::ChannelSegment &segment = tile.segments[i];
                const glm::vec2 middle = 0.5f * (segment.from + segment.to), along = glm::normalize(segment.to - segment.from), aside = {-along.y, along.x};
                const float half = 50.0f + segment.halfWidth.x;
                bool wet = false, wetBefore = false;
                float level = 0, levelBefore = 0;
                for (float across = -half; across <= half; across += STEP) {
                    const calc::TerrainColumn column = calc::terrain_column(middle + aside * across, seed);
                    const calc::FloodGround ground = calc::flood_ground(column, seed);
                    const calc::InlandWater with = calc::flooded_water(column, ground, 1.0f);
                    const float surface = calc::surface_height(column, seed);
                    const bool dry = column.water.weight <= 0.5f;

                    // no cliffs, pits and mouths of caves, whose surface is another one
                    const bool open = column.cliff.rise <= 0.0f && column.mouth.open <= 0.0f && ground.rise > 0.1f;
                    if (open) off = std::max(off, std::abs(column.height + ground.lift - surface));
                    hollows += open && dry && surface < ground.level - 1.0f;
                    flooded += open && dry && surface < ground.level - 1.0f && with.weight > 0.5f && with.level > surface;
                    hanging += across > -half && wet && with.weight <= 0.5f && level > surface + 1.0f;
                    dryHanging += across > -half && wetBefore && dry && levelBefore > surface + 1.0f;
                    wet = with.weight > 0.5f;
                    level = with.level;
                    wetBefore = !dry;
                    levelBefore = column.water.level;
                }
            }
        }
        std::printf("       %u places in hollows, %u of them flooded, %u edges of a flood in the air, %u of the rivers in dry weather, ground off by up to %.2f m\n", hollows, flooded, hanging,
                    dryHanging, off);
        check(hollows > 50 && off < 3.0f, "a flood knows the hollows beside the rivers");
        check(hanging <= dryHanging, "the flood leaves no more edges in the air than the rivers in dry weather");
    }

    /** Where the water gets: out of the bed onto low land, not into the sea or the lakes, without an edge that hangs in the air. */
    void testFloodedLand() {
        // m, what the noise of the ground does under every shore
        constexpr float ROUGH = 0.5f;
        uint32_t places = 0, covered = 0, cut = 0, steps = 0, calm = 0, moving = 0, edges = 0;
        bool dry = true, still = true, upward = true;
        float deepest = 0;
        for (const uint32_t seed: {1337u, 7u}) {
            const calc::WaterTile &tile = calc::water_tile({0, 0}, seed);
            for (size_t i = 0; i < tile.segments.size(); i += 7) {
                const calc::ChannelSegment &segment = tile.segments[i];
                const glm::vec2 middle = 0.5f * (segment.from + segment.to), along = glm::normalize(segment.to - segment.from), aside = {-along.y, along.x};
                const float half = 90.0f + segment.halfWidth.x;
                float levelBefore = 0;
                bool coveredBefore = false;
                for (float across = -half; across <= half; across += 1.0f) {
                    const calc::TerrainColumn column = calc::terrain_column(middle + aside * across, seed);
                    const calc::FloodGround ground = calc::flood_ground(column, seed);
                    const calc::InlandWater without = calc::flooded_water(column, ground, 0.0f), with = calc::flooded_water(column, ground, 1.0f);
                    ++places;
                    dry &= without.level == column.water.level && without.weight == column.water.weight && without.kind == column.water.kind;
                    upward &= ground.rise >= 0.0f && with.weight >= column.water.weight;
                    deepest = std::max(deepest, ground.rise);

                    // the sea, lakes, craters and the cold
                    const bool lake = column.water.kind != calc::InlandWater::RIVER && column.water.kind != calc::InlandWater::NONE;
                    const bool frozen = calc::climate_temperature_sea(column.xz, seed) - 0.0065f * std::max(column.height, 0.0f) < -7.0f;
                    still &= !(lake || frozen || ground.level < 0.0f) || ground.rise < 0.02f;
                    const bool covers = with.weight > 0.5f;
                    const float surface = calc::surface_height(column, seed);
                    covered += covers && with.level > surface && (column.water.weight <= 0.5f || column.water.level <= surface);

                    // at the edge the water has to lie under the ground
                    const bool edge = across > -half && covers != coveredBefore && column.water.weight <= 0.5f;
                    edges += edge;
                    cut += edge && (covers ? with.level : levelBefore) > surface + ROUGH;
                    if (covers && coveredBefore && across > -half) {
                        ++moving;
                        steps += std::abs(with.level - levelBefore) > 1.0f && std::max(with.level, levelBefore) > surface;
                    }
                    levelBefore = with.level;
                    coveredBefore = covers;
                    calm += ground.rise <= 0.0f;
                }
            }
        }
        std::printf("       %u places, %u covered by a flood, %u edges, %u of them in the air, %u steps of the surface in %u, up to %.2f m\n", places, covered, edges, cut, steps, moving, deepest);
        check(dry, "without a flood the rivers are as they were");
        check(upward && deepest > 1.2f && deepest < 1.8f, "the water only rises, up to one metre and a half");
        check(still, "lakes, the sea, craters and frozen rivers keep their level");
        check(covered * 40 > places, "the rivers leave their beds");
        check(edges > 100 && cut * 40 <= edges && steps * 200 <= moving, "the water ends at the ground, without a step");
    }

    /** Along a river: towards a waterfall, a lake and the sea the flood ends slowly. */
    void testFloodAlongRivers() {
        uint32_t lips = 0, pieces = 0, jumps = 0;
        bool ends = true;
        for (const uint32_t seed: {1337u, 7u}) {
            const calc::WaterTile &tile = calc::water_tile({0, 0}, seed);
            for (const calc::ChannelLip &lip: tile.lips) {
                ++lips;
                ends &= calc::flood_ground(calc::terrain_column(lip.xz + lip.upstream * 4.0f, seed), seed).rise < 0.05f;
            }
            for (size_t i = 0; i < tile.segments.size(); i += 5) {
                const calc::ChannelSegment &segment = tile.segments[i];
                const glm::vec2 way = glm::normalize(segment.to - segment.from);
                float before = -1.0f;
                for (float along = 0; along < glm::distance(segment.from, segment.to); along += 2.0f) {
                    const calc::TerrainColumn column = calc::terrain_column(segment.from + way * along, seed);
                    const float rise = calc::flood_ground(column, seed).rise;
                    const bool inside = column.water.kind == calc::InlandWater::RIVER && column.water.weight > 0.9f;
                    pieces += inside && before >= 0.0f;
                    jumps += inside && before >= 0.0f && std::abs(rise - before) > 0.2f;
                    before = inside ? rise : -1.0f;
                }
            }
        }
        std::printf("       %u waterfalls, %u pieces of rivers, %u with a step\n", lips, pieces, jumps);
        check(lips > 5 && ends, "no flood goes over the lip of a waterfall");
        check(pieces > 1000 && jumps * 500 <= pieces, "along a river it changes slowly");
    }
} // namespace
