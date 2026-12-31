//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Traces of the water: stones in rivers, the level of the water, weed, the wave equation of near_water.comp.

#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include "terrain/Puddles.hpp"
#include "vegetation/TreeGenerator.hpp"
#include "vegetation/WaterStonePlacement.hpp"

namespace {
    /** Stones stand in shallow water that does not freeze, rooted in the ground, the same ones in every call. */
    void testWaterStones() {
        size_t found = 0, out = 0;
        bool same = true, level = true, shallow = true, rooted = true, size = true, allowed = true;
        for (const uint32_t seed: {1337u, 4242u}) {
            // cells beside the rivers and the coast that a coarse net finds
            uint32_t cells = 0;
            for (int32_t i = 0; i < 40000 && cells < 60; ++i) {
                const glm::ivec2 cell = {(i % 200) * 23 - 2300, (i / 200) * 23 - 2300};
                const auto middle = glm::vec2((glm::dvec2(cell) + 0.5) * PLANT_CELL);
                const calc::TerrainColumn column = calc::terrain_column(middle, seed);
                if (column.water.kind != calc::InlandWater::RIVER && column.water.kind != calc::InlandWater::LAKE) continue;
                ++cells;
                const std::vector<WaterStone> stones = placeWaterStones(seed, cell), again = placeWaterStones(seed, cell);
                same &= stones.size() == again.size();
                for (const WaterStone &stone: stones) {
                    ++found;
                    out += stone.above > 0.0f;
                    const auto xz = glm::vec2(stone.at);
                    const calc::TerrainColumn there = calc::terrain_column(xz, seed);
                    const float ground = calc::surface_height(there, seed), depth = stone.level - ground;
                    level &= std::abs(calc::water_level(there, ground, seed) - stone.level) < 1e-3f;
                    shallow &= depth > 0.09f && depth < 1.11f;
                    rooted &= stone.plant.position.y < static_cast<double>(ground);
                    size &= stone.above < 0.55f && stone.above > -0.31f && stone.radius > 0.0f && stone.radius < 3.0f;
                    allowed &= there.water.kind != calc::InlandWater::LAVA && there.water.kind != calc::InlandWater::CRATER;
                }
            }
        }
        std::printf("       %zu water stones, %zu look out\n", found, out);
        check(same, "stones in the water are the same in every call");
        check(level && shallow && allowed, "they stand in shallow water, not in craters");
        check(rooted && size, "they sit in the ground, their tops near the surface");
        check(found > 40 && out * 10 > found * 4 && out < found, "there are enough, some look out, some do not");
    }

    /** water_level tells water where water_underfoot does. */
    void testWaterLevel() {
        const uint32_t seed = 1337;
        uint32_t wet = 0, wrong = 0;
        bool above = true;
        for (int32_t i = 0; i < 6000; ++i) {
            const glm::vec2 xz = {static_cast<float>(i % 80) * 311.0f - 90000.0f, static_cast<float>(i / 80) * 397.0f - 70000.0f};
            const calc::TerrainColumn column = calc::terrain_column(xz, seed);
            const float ground = calc::surface_height(column, seed), level = calc::water_level(column, ground, seed);
            if (level == calc::NO_WATER) continue;
            ++wet;
            above &= level > ground;
            if (level < ground + 0.2f || column.swamp >= 0.5f) continue;
            const BiomeSample sample = climate::sample(xz, ground, 1.0f, seed);
            if (calc::freezes(level, sample.temperature)) continue;
            wrong += calc::water_underfoot({xz.x, ground, xz.y}, 0.0f, 0.0f, seed) < 0.5f;
        }
        check(wet > 100 && above, "water_level lies above the ground where there is water");
        std::printf("       water at %u places, dry for the feet at %u\n", wet, wrong);
        check(wrong * 100 <= wet, "the feet find the same water");
    }

    /** As many vertices as grass.vert draws, upright and of unit height. */
    void testWaterWeed() {
        bool drawn = true, upright = true;
        for (uint32_t form = 0; form < 4; ++form) {
            const VegetationMesh mesh = generateGrassTuft(1337, GRASS_SPECIAL + 4 * 15 + form);
            drawn &= mesh.indices.size() == 3 * GRASS_TUFT_TRIANGLES && std::ranges::all_of(mesh.indices, [&](const uint32_t i) { return i < mesh.vertices.size(); });
            upright &= mesh.height > 0.9f && mesh.height <= 1.001f && mesh.radius < 0.6f;
        }
        check(drawn, "weed has the triangles of a tuft");
        check(upright, "weed is as high as a tuft");
    }

    /** The scheme of near_water.comp stays calm at its largest step, and rings lose height. */
    void testRippleWaves() {
        constexpr int32_t SIDE = 64;
        constexpr float TEXELS = 16.0f, SPEED = 0.85f, SMOOTHING = 0.002f, DAMPING = 0.35f;
        bool calm = true, fading = true;
        for (const float dt: {0.004f, 0.016f, 0.04f}) {
            std::vector<glm::vec2> state(SIDE * SIDE), next(SIDE * SIDE);
            const auto at = [&](const int32_t x, const int32_t y) { return state[((y + SIDE) % SIDE) * SIDE + (x + SIDE) % SIDE]; };
            float highest = 0, last = 0;
            for (int32_t step = 0; step < 1500; ++step) {
                last = 0;
                for (int32_t i = 0; i < SIDE * SIDE; ++i) {
                    const int32_t x = i % SIDE, y = i / SIDE;
                    glm::vec2 s = at(x, y);
                    const glm::vec2 bend = (at(x + 1, y) + at(x - 1, y) + at(x, y + 1) + at(x, y - 1) - 4.0f * s) * TEXELS * TEXELS;
                    s.y += dt * (SPEED * SPEED * bend.x - DAMPING * s.y + SMOOTHING * bend.y);
                    const glm::vec2 d = (glm::vec2(x, y) - 32.0f) / (TEXELS * 0.14f);
                    const float q = glm::dot(d, d);
                    if (step < 10 && q < 9.0f) s.y += 0.05f * (1.0f - q) * std::exp(-q);
                    s.x = (s.x + dt * s.y) * std::exp(-0.15f * dt);
                    next[i] = s;
                    last = std::max(last, std::abs(s.x));
                }
                std::swap(state, next);
                highest = std::max(highest, last);
            }
            calm &= std::isfinite(last) && highest > 0.0005f && highest < 0.05f;
            fading &= last < 0.7f * highest;
        }
        check(calm, "ripples are stable at every step of time");
        check(fading, "ripples fade");
    }
} // namespace
