//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <set>
#include "app/SnowFalls.hpp"
#include "terrain/Climate.hpp"
#include "terrain/Wind.hpp"
#include "vegetation/PlantPlacement.hpp"
#include "vegetation/TreeGenerator.hpp"

namespace {
    void testWind() {
        float least = 100.0f, most = 0.0f, sum = 0.0f;
        constexpr uint32_t PLACES = 20000;
        for (uint32_t i = 0; i < PLACES; ++i) {
            const auto k = static_cast<float>(i);
            const float force = calc::wind_force({k * 13.7f - 90000.0f, k * 7.1f}, k * 0.31f, i % 2 == 0 ? 0.0f : 1.0f);
            least = std::min(least, force);
            most = std::max(most, force);
            if (i % 2 == 0) sum += force / (0.5f * static_cast<float>(PLACES));
        }
        check(least > 0.15f && most < 5.1f && most > 4.0f, "the wind blows with 0.2 to 5");
        check(sum > 0.4f && sum < 0.8f, "calm wind has the strength of before");
        for (const float far: {0.0f, 300000.0f, 10000000.0f}) {
            std::set<float> values;
            for (int32_t i = 0; i < 64 * 64; ++i) values.insert(calc::wind_hash({static_cast<int32_t>(far) / 17 + i % 64, i / 64}));
            check(values.size() > 4000, "gusts have as many strengths far from the origin");
        }
    }

    void testTreeSway() {
        constexpr float HEIGHT = 16.0f, CROWN = 0.7f * HEIGHT;
        float widest = 0.0f, gale = 0.0f, jump = 0.0f, moved = 0.0f;
        constexpr uint32_t STEPS = 6000;
        glm::vec2 before = {};
        for (uint32_t i = 0; i < STEPS; ++i) {
            const float time = static_cast<float>(i) / 60.0f;
            const calc::TreeSway sway = calc::tree_sway({120.0f, 40.0f}, HEIGHT, 1.0f, time, 0.0f, 20.0f);

            // a leaf 4 m from the trunk in the middle of the crown
            const glm::vec2 at = CROWN * sway.lean + 4.0f * sway.twist * glm::vec2(-calc::WIND_DIRECTION.y, calc::WIND_DIRECTION.x);
            if (i > 0) jump = std::max(jump, glm::distance(at, before));
            const calc::TreeSway later = calc::tree_sway({120.0f, 40.0f}, HEIGHT, 1.0f, time + 1.0f, 0.0f, 20.0f);
            moved += glm::length(CROWN * (later.lean - sway.lean) + 4.0f * (later.twist - sway.twist) * glm::vec2(-calc::WIND_DIRECTION.y, calc::WIND_DIRECTION.x)) / STEPS;
            before = at;
            widest = std::max(widest, CROWN * glm::length(sway.lean));
            gale = std::max(gale, CROWN * glm::length(calc::tree_sway({120.0f, 40.0f}, HEIGHT, 1.0f, time, 1.0f, 20.0f).lean));
        }
        std::printf("       crown: %.1f cm calm, %.1f cm gale, %.2f cm per picture, %.1f cm per second\n", 100 * widest, 100 * gale, 100 * jump, 100 * moved);
        check(widest > 0.02f && widest < 0.35f, "patches of light move by centimetres in calm wind");
        check(gale > 2.0f * widest && gale < 0.4f * CROWN, "and farther in a gale");
        check(jump < 0.01f, "they never jump");
        check(moved > 0.02f && moved < 0.12f, "one sees them move within a second");
        const calc::TreeSway bush = calc::tree_sway({5.0f, 5.0f}, 1.5f, 1.0f, 3.0f, 1.0f, 5.0f), far = calc::tree_sway({5.0f, 5.0f}, 20.0f, 1.0f, 3.0f, 1.0f, 95.0f);
        check(bush.twist == 0.0f && far.twist == 0.0f && far.lean == glm::vec2(0.0f), "bushes and what is far away stand still");
    }

    /** A cliff laid over the border of two biomes: no share jumps while it grows. */
    void testThirdBiome() {
        bool smooth = true;
        for (const float blend: {0.1f, 0.3f, 0.45f}) {
            std::array<float, 3> before = {1.0f - blend, blend, 0.0f};
            for (uint32_t i = 0; i <= 1000; ++i) {
                BiomeSample s = {Biome::MOSS_FOREST, Biome::SNOWY_TAIGA, blend, 0.0f, 0.5f};
                climate::overlay_third(s, Biome::ALPINE, static_cast<float>(i) / 1000.0f);
                std::array<float, 3> shares = {};
                const auto slot = [](const Biome biome) { return biome == Biome::MOSS_FOREST ? 0u : biome == Biome::SNOWY_TAIGA ? 1u : 2u; };
                shares[slot(s.primary)] += 1.0f - s.blend;
                shares[slot(s.secondary)] += s.blend;
                for (size_t k = 0; k < 3; ++k) smooth &= std::abs(shares[k] - before[k]) < 0.04f;
                smooth &= s.blend >= 0.0f && s.blend <= 0.5001f;
                before = shares;
            }
        }
        check(smooth, "a cliff on the border of two biomes fades in");
    }

    void testSnowLoad() {
        const auto load = [](const Biome biome, const float temperature, const float height = 300.0f, const float heat = 0.0f) {
            return climate::snow_load({biome, biome, 0.0f, temperature, 0.5f}, {80.0f, height, -40.0f}, 1.0f, heat);
        };
        check(load(Biome::SNOWY_TAIGA, -2.0f) > 0.9f && load(Biome::TUNDRA, -12.0f) > 0.99f, "trees of the taiga and of cold heights are white");
        check(load(Biome::TUNDRA, -5.0f) == 0.0f && load(Biome::CONIFEROUS, 3.0f) == 0.0f && load(Biome::RAINFOREST, 26.0f) == 0.0f, "none where the ground has none");
        check(load(Biome::VOLCANIC, -12.0f) < 0.11f && load(Biome::SNOWY_TAIGA, -8.0f, 300.0f, 0.5f) == 0.0f, "nor on warm ground and beside lava");
        float polar = 0;
        for (int32_t k = 0; k < 400; ++k) {
            const glm::vec3 at = {37.0f * static_cast<float>(k % 20), 300.0f, 41.0f * static_cast<float>(k / 20)};
            polar += climate::snow_load({Biome::POLAR_DESERT, Biome::POLAR_DESERT, 0.0f, -15.0f, 0.3f}, at, 1.0f, 0.0f) / 400.0f;
        }
        check(polar > 0.1f && polar < 0.5f && load(Biome::EXTREME, -20.0f, 7000.0f) < 0.45f, "little where the wind takes it");

        // a third of snow is hardly seen on the ground between the heights of the other materials
        check(load(Biome::MOSS_TUNDRA, -7.9f) < 0.08f && load(Biome::MOSS_TUNDRA, -9.5f) > 0.5f, "no more than the ground shows");
        const BiomeSample there = {Biome::TUNDRA, Biome::TUNDRA, 0.0f, -14.0f, 0.5f};
        check(climate::snow_load(there, {0.0f, 300.0f, 0.0f}, 0.45f, 0.0f) < 0.1f, "none on ground too steep for it");

        // a cell of a snowy taiga: every tree has its share, caves and warm places have none
        const auto spot = findBiomeSpot(1337, {0.0f, 0.0f}, Biome::SNOWY_TAIGA, 1.7f);
        check(spot.has_value(), "there is a snowy taiga");
        if (!spot) return;
        uint32_t snowy = 0, all = 0;
        const glm::ivec2 cell = glm::floor(glm::dvec2(spot->eye.x, spot->eye.z) / PLANT_CELL);
        for (int32_t k = 0; k < 9; ++k) {
            for (const Plant &plant: placePlants(1337, cell + glm::ivec2(k % 3 - 1, k / 3 - 1), false)) {
                ++all;
                snowy += plant.snow > 100 && plant.frozen ? 1 : 0;
            }
        }
        std::printf("       %u of %u trees white\n", snowy, all);
        check(all > 20 && snowy * 10 > all * 9, "the trees of the taiga carry snow");
    }

    void testSnowMesh() {
        constexpr uint32_t SEED = 1337;
        const auto &all = defaultSpecies();
        uint64_t vertices = 0;
        for (const char *name: {"눈 덮인 가문비", "가문비나무", "눈잣나무", "소나무", "자작나무", "바위", "큰 바위", "쓰러진 통나무", "선돌"}) {
            const auto species = std::ranges::find(all, name, &TreeSpecies::name);
            const auto index = static_cast<uint32_t>(species - all.begin());
            bool deterministic = true, inside = true, groups = true;
            uint32_t most = 0, least = 1u << 30, boughs = 0;
            for (uint32_t variant = 0; variant < 4; ++variant) {
                const VegetationMesh host = generateTree(*species, SEED, index, variant), snow = generateSnow(*species, SEED, index, variant);
                const VegetationMesh again = generateSnow(*species, SEED, index, variant);
                deterministic = deterministic && again.vertices.size() == snow.vertices.size() &&
                                std::memcmp(again.vertices.data(), snow.vertices.data(), sizeof(VegetationVertex) * snow.vertices.size()) == 0;
                glm::vec3 low(1e9f), high(-1e9f);
                for (const VegetationVertex &v: host.vertices) {
                    low = glm::min(low, v.position);
                    high = glm::max(high, v.position);
                }
                for (const VegetationVertex &v: snow.vertices) {
                    inside = inside && glm::all(glm::greaterThan(v.position, low - 0.2f)) && glm::all(glm::lessThan(v.position, high + 0.2f));
                    const uint32_t bough = v.packed >> 16 & 31u;
                    groups = groups && (bough == 31u || bough < snow.boughs.size());
                }
                for (const glm::vec4 &bough: snow.boughs) inside = inside && glm::all(glm::greaterThan(glm::vec3(bough), low - 0.2f)) && glm::all(glm::lessThan(glm::vec3(bough), high + 0.2f));
                most = std::max(most, snow.triangles());
                least = std::min(least, snow.triangles());
                boughs = std::max(boughs, static_cast<uint32_t>(snow.boughs.size()));
                vertices += snow.vertices.size();
                check(!snow.castsShadow, "no BLAS for snow");
            }
            std::printf("       %s: %u .. %u triangles, %u boughs\n", name, least, most, boughs);
            check(deterministic && inside && groups && least > 0 && most <= 2400, "cushions lie on their host, the same every time");
            check(species->archetype != TreeArchetype::CONIFER || species->height.y < 10.0f || boughs == 16, "the boughs of a conifer can shed them");
        }
        std::printf("       %.0f k vertices\n", static_cast<double>(vertices) * 1e-3);
        check(vertices < 100000, "they fit into the pool");
        const auto palm = std::ranges::find(all, "야자수", &TreeSpecies::name);
        check(generateSnow(*palm, SEED, static_cast<uint32_t>(palm - all.begin()), 0).triangles() == 0, "none on palms");
    }

    void testSnowFalls() {
        constexpr uint32_t SEED = 1337;
        constexpr float STEP = 0.05f, HOUR = 3600.0f;
        std::vector<glm::vec4> boughs;
        for (uint32_t b = 0; b < 16; ++b) boughs.emplace_back(2.0f * std::cos(static_cast<float>(b)), 3.0f + 0.2f * static_cast<float>(b), 2.0f * std::sin(static_cast<float>(b)), 0.2f);
        std::vector<SnowHost> hosts;
        for (uint32_t i = 0; i < 24; ++i) {
            const float angle = static_cast<float>(i) * 0.7f, away = 6.0f + static_cast<float>(i);
            const glm::vec2 xz = away * glm::vec2(std::cos(angle), std::sin(angle));
            hosts.push_back({.position = {xz.x, calc::surface_height(xz.x, xz.y, SEED), xz.y}, .yaw = angle, .scale = 1.0f, .boughs = boughs});
        }
        const glm::dvec3 camera = {0.0, calc::surface_height(0.0f, 0.0f, SEED) + 1.7, 0.0};
        for (const float gale: {0.0f, 1.0f}) {
            SnowFalls falls;
            size_t most = 0, remembered = 0;
            uint32_t started = 0;
            bool near = true, whole = true;
            for (float time = 0.0f; time < HOUR; time += STEP) {
                falls.update(STEP, time, gale, SEED, camera, hosts);
                for (const SnowFalls::Fall &fall: falls.getFalls()) {
                    started += fall.age < 0.5f * STEP ? 1u : 0u;
                    near = near && glm::distance(fall.from, camera) < SnowFalls::REACH && fall.from.y > fall.ground;
                }
                most = std::max(most, falls.getFalls().size());
                size_t bare = 0;
                for (const auto &[host, bits]: falls.getBareBoughs()) {
                    bare += static_cast<size_t>(std::popcount(bits));
                    whole = whole && bits < 1u << 16;
                }
                remembered = std::max(remembered, bare);
            }
            std::printf("       %s: %u in an hour, at most %zu at once, %zu bare\n", gale > 0.0f ? "gale" : "calm", started, most, remembered);
            check(gale > 0.0f ? started > 600 && started < 2500 : started >= 50 && started <= 130, "now and then in calm air, one after the other in a gale");
            check(most <= (gale > 0.0f ? SnowFalls::MOST : SnowFalls::MOST_CALM) && remembered <= SnowFalls::REMEMBERED && near && whole, "never too many");
        }
        SnowFalls none;
        for (uint32_t i = 0; i < 10000; ++i) none.update(1.0f, static_cast<float>(i), 1.0f, SEED, camera, {});
        check(none.getFalls().empty() && none.getBareBoughs().empty(), "none without trees");
    }
} // namespace
