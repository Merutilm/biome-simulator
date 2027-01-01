//
// Created by Claude Opus 5.6 on 2027-01-01.
//

#include "NearGround.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include "terrain/Density.hpp"
#include "terrain/Puddles.hpp"
#include "vegetation/GroundPlacement.hpp"

namespace merutilm::biome {

    namespace {
        constexpr double CELL = Constants::BASE_VOXEL;

        /** Water that one stands in, not lava. */
        float waterOf(const calc::TerrainColumn &column, const uint32_t seed) {
            const calc::InlandWater &water = column.water;
            const bool wet = water.kind != calc::InlandWater::NONE && water.kind != calc::InlandWater::LAVA && water.weight > 0.0f;
            const float level = wet ? water.level : calc::NO_WATER;
            return column.swamp > 0.5f ? std::max(level, calc::swamp_level(column.height, calc::swamp_standing_at(column.xz, column.height, seed))) : level;
        }

        /** The same while the river is flooded. base: height of the column */
        float raised(const float water, const float base, const calc::FloodGround &ground, const float flood) {
            if (ground.rise * flood <= 0.0f) return water;
            const float depth = calc::flood_depth(ground, base, flood);
            return calc::flood_cover(ground, depth, flood) > 0.5f ? std::max(water, base + ground.lift + depth) : water;
        }
    } // namespace

    void NearGround::clear() {
        if (looks.valid()) looks.wait();
        looks = {};
        wanted.clear();
        corners.clear();
    }

    void NearGround::update(const uint32_t seed, const calc::FloodField &flood) {
        field = flood;
        if (looks.valid()) {
            if (looks.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
            if (corners.size() > MOST) corners.clear();
            for (const auto &[key, point]: looks.get()) corners.emplace(key, point);

            // some of them were missed again in the meantime
            std::erase_if(wanted, [&](const glm::ivec2 &corner) { return corners.contains(keyOf(corner)); });
        }
        if (wanted.empty()) return;
        looks = std::async(std::launch::async, [seed, corners = std::exchange(wanted, {})] {
            Looks found;
            for (const glm::ivec2 &corner: corners) found.emplace_back(keyOf(corner), cornerOf(corner, seed));
            return found;
        });
    }

    bool NearGround::knows(const glm::dvec2 &at) {
        const glm::ivec2 first = glm::ivec2(glm::floor(at / CELL));
        bool known = true;
        for (int32_t i = 0; i < 4; ++i) {
            const glm::ivec2 corner = first + glm::ivec2(i & 1, i >> 1);
            if (!corners.contains(keyOf(corner))) {
                known = false;
                if (wanted.size() < BATCH && std::ranges::find(wanted, corner) == wanted.end()) wanted.push_back(corner);
            }
        }
        return known;
    }

    std::optional<NearGround::Point> NearGround::at(const glm::dvec2 &at) const {
        const glm::dvec2 cell = glm::floor(at / CELL);
        const glm::vec2 part = at / CELL - cell;
        const float flood = field.at(glm::vec2(at)).x;
        float height = 0, water = 0, wet = 0, lowest = 1e9f, highest = -1e9f;
        for (int32_t i = 0; i < 4; ++i) {
            const glm::ivec2 side = {i & 1, i >> 1};
            const auto known = corners.find(keyOf(glm::ivec2(cell) + side));
            if (known == corners.end()) return std::nullopt;
            const Corner &corner = known->second;
            const float level = raised(corner.water, corner.base, corner.flood, flood);
            const float share = (side.x == 1 ? part.x : 1.0f - part.x) * (side.y == 1 ? part.y : 1.0f - part.y);
            height += share * corner.height;
            lowest = std::min(lowest, corner.height);
            highest = std::max(highest, corner.height);
            if (level > calc::NO_WATER) {
                water += (share + 1e-4f) * level;
                wet += share + 1e-4f;
            }
        }
        if (highest - lowest > WALL) return std::nullopt;
        return Point{.height = height, .water = wet > 0.0f ? water / wet : calc::NO_WATER};
    }

    NearGround::Point NearGround::lookAt(const glm::dvec2 &at, const uint32_t seed, const calc::FloodField &flood) {
        const calc::TerrainColumn column = calc::terrain_column({static_cast<float>(at.x), static_cast<float>(at.y)}, seed);
        const float risen = flood.at(column.xz).x, water = waterOf(column, seed);
        const calc::FloodGround ground = risen > 0.0f ? calc::flood_ground(column, seed) : calc::FloodGround{};
        return {.height = calc::surface_height(column, seed), .water = raised(water, column.height, ground, risen)};
    }

    NearGround::Point NearGround::cornerAt(const glm::ivec2 &corner, const uint32_t seed) {
        const Corner looked = cornerOf(corner, seed);
        return {.height = looked.height, .water = looked.water};
    }

    NearGround::Corner NearGround::cornerOf(const glm::ivec2 &corner, const uint32_t seed) {
        const calc::TerrainColumn column = calc::terrain_column(glm::vec2(corner) * Constants::BASE_VOXEL, seed);
        const float height = DrawnGround::cornerOf(column, seed);
        return {.height = std::isfinite(height) ? height : calc::surface_height(column, seed), .water = waterOf(column, seed), .base = column.height, .flood = calc::flood_ground(column, seed)};
    }

    uint64_t NearGround::keyOf(const glm::ivec2 &corner) { return static_cast<uint64_t>(static_cast<uint32_t>(corner.x)) << 32 | static_cast<uint32_t>(corner.y); }
} // namespace merutilm::biome
