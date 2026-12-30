//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "MapCursor.hpp"

#include <algorithm>
#include <chrono>

namespace merutilm::biome::ui {

    const std::optional<MapPlace> &MapCursor::follow(const glm::vec2 xz, const uint32_t seed, const bool rivers, const std::optional<float> level) {
        if (pending.valid() && pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready) latest = pending.get();
        const bool moved = !latest || latest->xz != xz || latest->seed != seed || latest->level != level;
        if (!pending.valid() && moved) {
            pending = level ? std::async(std::launch::async, readPassage, xz, seed, *level) : std::async(std::launch::async, read, xz, seed, rivers);
        }
        return latest;
    }

    MapPlace MapCursor::read(const glm::vec2 xz, const uint32_t seed, const bool rivers) {
        float height, mountain;
        calc::InlandWater water;
        if (rivers) {
            const calc::TerrainColumn column = calc::terrain_column(xz, seed);
            height = calc::surface_height(column, seed);
            water = column.water;
        } else {
            height = calc::base_height_dry(xz, seed, &mountain);
        }
        const climate::ClimateColumn column = climate::climate_column(xz, seed);
        const CaveShares caves = climate::cave_shares({xz.x, height - MAP_CAVE_DEPTH, xz.y}, MAP_CAVE_DEPTH, climate::cave_surroundings(column, height), seed);
        return {.xz = xz,
                .seed = seed,
                .height = height,
                .biome = climate::sample(column, height, 1.0f, water).primary,
                .cave = commonest(caves)};
    }

    MapPlace MapCursor::readPassage(const glm::vec2 xz, const uint32_t seed, const float level) {
        const calc::TerrainColumn column = calc::terrain_column(xz, seed);
        const Passage passage = calc::passage_at(column, level, seed);
        const CaveSurroundings above = climate::cave_surroundings(climate::climate_column(xz, seed), column.height);
        return {.xz = xz,
                .seed = seed,
                .height = column.height,
                .cave = commonest(climate::cave_shares({xz.x, passage.ground, xz.y}, column.height - passage.ground, above, seed)),
                .level = level,
                .passage = passage};
    }

    CaveBiome MapCursor::commonest(const CaveShares &caves) {
        return static_cast<CaveBiome>(std::ranges::max_element(caves.shares) - caves.shares.begin());
    }
} // namespace merutilm::biome::ui
