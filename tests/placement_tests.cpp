//
// Created by Claude Opus 5.6 on 2026-12-26.
//

// CPU tests of the terrain surface, the continents, the halls and the placement: fast paths against plain searches,
// results against known values.
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <random>
#include <set>
#include <sstream>
#include <thread>
#include "terrain/ChunkKey.hpp"
#include "terrain/Density.hpp"
#include "app/Footsteps.hpp"
#include "terrain/Passages.hpp"
#include "terrain/Puddles.hpp"
#include "app/Lightning.hpp"
#include "app/SoundDirector.hpp"
#include "app/WalkMotion.hpp"
#include "app/WeatherCycle.hpp"
#include "audio/SoundScape.hpp"
#include "localization/Localization.hpp"
#include "terrain/RegionSearch.hpp"
#include "terrain/SeaWaves.hpp"
#include "terrain/SmokePlumes.hpp"
#include "vegetation/CavePlacement.hpp"
#include "vegetation/FarTrees.hpp"
#include "vegetation/PlantPlacement.hpp"
#include "vegetation/RuinPlacement.hpp"
#include "vegetation/TreeGenerator.hpp"
#include "wildlife/MammalRig.hpp"
#include "wildlife/Wildlife.hpp"

using namespace merutilm::biome;

namespace {
    uint32_t failures = 0;

    void check(const bool ok, const char *what) {
        std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
        failures += ok ? 0 : 1;
    }

    /** surface_height by its definition: the first solid sample from above, on the plain density. */
    float plainSurface(const float x, const float z, const uint32_t seed) {
        const calc::TerrainColumn column = calc::terrain_column({x, z}, seed);
        const bool wall = std::abs(column.cliff.line.distance) < calc::CLIFF_REACH;
        const float h = wall ? column.cliff.low : column.height;
        float y = h + 34.0f + (wall ? column.cliff.rise : 0.0f);
        while (y > h - 80.0f && calc::terrain_density({x, y, z}, seed) <= 0.0f) y -= 1.0f;
        float lo = y, hi = y + 1.0f;
        for (uint32_t i = 0; i < 12; ++i) {
            const float mid = 0.5f * (lo + hi);
            (calc::terrain_density({x, mid, z}, seed) > 0.0f ? lo : hi) = mid;
        }
        return 0.5f * (lo + hi);
    }

    void testSurface() {
        std::mt19937 random(1);
        const auto coordinate = [&random] { return static_cast<float>(random() % 60000) - 30000.0f; };
        bool same = true, above = true;
        for (const uint32_t seed: {1337u, 1u, 7u}) {
            for (uint32_t i = 0; i < 200; ++i) {
                const float x = coordinate(), z = coordinate();
                const float y = calc::surface_height(x, z, seed);
                same = same && y == plainSurface(x, z, seed);
                const float floor = calc::floor_below(x, y + 5.0f, z, seed, 40.0f);
                above = above && std::abs(floor - y) < 0.5f;
            }
        }
        check(same, "surface_height equals the plain search");
        check(above, "floor_below finds the surface from 5 m above it");
    }

    /** The world starts on a coast near the origin, and lakes on a plateau are level. */
    void testContinent() {
        bool onLand = true;
        for (const uint32_t seed: {1337u, 1u, 7u}) {
            const glm::dvec3 eye = findSpawn(seed, 1.7f).eye;
            onLand = onLand && eye.y > 1.7 && std::hypot(eye.x, eye.z) < 110000.0;
        }
        check(onLand, "the spawn is on land near the origin");

        // the lakes of a high plateau
        bool level = true;
        uint32_t lakes = 0;
        for (const calc::Lake &lake: calc::water_tile({13, -108}, 1337).lakes) {
            if (lake.radius < 200.0f || calc::continent(lake.centre, 1337).plateau < 3000.0f) continue;
            ++lakes;
            for (int32_t i = 0; i < 64; ++i) {
                const glm::vec2 offset = glm::vec2(i % 8 - 4, i / 8 - 4) * 0.12f * lake.radius;
                const calc::InlandWater water = calc::inland_water(lake.centre + offset, 1337);
                level = level && (water.kind != calc::InlandWater::LAKE || water.level == lake.level);
            }
            level = level && calc::inland_water(lake.centre, 1337).kind == calc::InlandWater::LAKE;
        }
        level = level && lakes > 0;
        check(level, "a lake on a plateau is level");
    }

    /** Halls exist at depth and stay closed near the surface, whatever the zone. */
    void testHalls() {
        std::mt19937 random(2);
        const auto coordinate = [&random] { return static_cast<float>(random() % 60000) - 30000.0f; };
        uint32_t deep = 0, shallow = 0;
        for (uint32_t i = 0; i < 200000; ++i) {
            const glm::vec3 p = {coordinate(), coordinate(), coordinate()};
            deep += calc::cave_hall(p, 1.0f, 200.0f, 0.0f, 1337) < 0.0f;
            shallow += calc::cave_hall(p, 1.0f, 20.0f, 0.0f, 1337) < 0.0f;
        }
        check(deep > 0, "halls exist at depth");
        check(shallow == 0, "halls stay closed near the surface");
    }

    /** Every biome can be reached from the origin, and stands at the place that was found for it. */
    void testBiomes() {
        constexpr uint32_t SEED = 3806370;
        const auto count = static_cast<uint32_t>(Biome::COUNT);
        std::vector<char> found(count, 1), matching(count, 1);
        {
            // the sea and the extreme heights have searches of their own
            std::atomic<uint32_t> next = static_cast<uint32_t>(Biome::COAST);
            std::vector<std::jthread> threads;
            for (uint32_t t = 0; t < std::clamp(std::thread::hardware_concurrency(), 1u, 8u); ++t) {
                threads.emplace_back([&] {
                    for (uint32_t b = next++; b < count; b = next++) {
                        const auto target = static_cast<Biome>(b);
                        const auto spot = target == Biome::EXTREME ? std::nullopt : findBiomeSpot(SEED, {0.0f, 0.0f}, target, 1.7f);
                        found[b] = spot.has_value() || target == Biome::EXTREME;
                        if (!spot) continue;
                        const glm::vec2 xz = {spot->eye.x, spot->eye.z};
                        const calc::TerrainColumn column = calc::terrain_column(xz, SEED);

                        // bare rock of the mountains lies on slopes only
                        const glm::vec2 slope = {calc::terrain_column(xz + glm::vec2(4.0f, 0.0f), SEED).height - column.height,
                                                 calc::terrain_column(xz + glm::vec2(0.0f, 4.0f), SEED).height - column.height};
                        const float upY = target == Biome::ALPINE ? 4.0f / std::sqrt(16.0f + glm::dot(slope, slope)) : 1.0f;
                        const BiomeSample there = climate::sample(climate::climate_column(xz, SEED), column.height, upY, column.water);
                        matching[b] = there.primary == target || there.secondary == target;
                    }
                });
            }
        }
        for (uint32_t b = 0; b < count; ++b) {
            if (!found[b] || !matching[b]) std::printf("       %s: %s\n", BIOME_NAMES[b], found[b] ? "another biome there" : "not found");
        }
        check(std::ranges::count(found, 0) == 0, "every biome is found");
        check(std::ranges::count(matching, 0) == 0, "the biomes stand where they were found");
    }

    /** Dunes, terraces and karst rise ahead of the place that is found for them. */
    void testShapes() {
        constexpr uint32_t SEED = 3806370;
        for (const auto [target, least]: {std::pair(Biome::DUNES, 5.0f), std::pair(Biome::TERRACE_STEPPE, 10.0f), std::pair(Biome::KARST, 50.0f)}) {
            const auto spot = findBiomeSpot(SEED, {0.0f, 0.0f}, target, 1.7f);
            float highest = -1e9f;
            if (spot) {
                const glm::vec2 eye = {spot->eye.x, spot->eye.z};
                const glm::vec2 ahead = glm::normalize(glm::vec2(spot->lookAt.x, spot->lookAt.z) - eye);
                for (float d = 60.0f; d <= 400.0f; d += 10.0f) {
                    highest = std::max(highest, calc::terrain_column(eye + d * ahead, SEED).height - static_cast<float>(spot->eye.y));
                }
            }
            std::printf("       %s: %.0f m above the eye ahead\n", BIOME_NAMES[static_cast<size_t>(target)], highest);
            check(highest > least, "the shape of the biome is in view");
        }
    }

    /** The lighter and darker rings of a trunk keep the hue of its bark. */
    void testBarkHues() {
        const auto &all = defaultSpecies();
        const auto baobab = std::ranges::find(all, "바오밥", &TreeSpecies::name);
        const VegetationMesh mesh = generateTree(*baobab, 1337, static_cast<uint32_t>(baobab - all.begin()), 0);
        float worst = 0.0f;
        for (const VegetationVertex &v: mesh.vertices) {
            if (v.packed >> 30 != static_cast<uint32_t>(VegetationMaterial::BARK)) continue;
            const glm::vec3 levels = {v.packed >> 16 & 31u, v.packed >> 21 & 31u, v.packed >> 26 & 15u};
            const glm::vec3 c = levels * levels / glm::vec3(961.0f, 961.0f, 225.0f);
            const glm::vec3 hue = c / (c.r + c.g + c.b) - baobab->barkColor / (baobab->barkColor.r + baobab->barkColor.g + baobab->barkColor.b);
            worst = std::max(worst, glm::length(hue));
        }
        std::printf("       greatest difference in hue %.4f\n", worst);
        check(worst < 0.022f, "the bark has one hue");
    }

    // rounding far away from the origin: a few centimetres
    constexpr float LOOSE = 0.05f;

    /** Density between the corners of the 2 m voxels: the surface that is drawn. */
    float drawnDensity(const glm::vec3 p, const uint32_t seed) {
        const glm::vec3 q = p / Constants::BASE_VOXEL, cell = glm::floor(q), f = q - cell;
        float sum = 0.0f;
        for (uint32_t k = 0; k < 8; ++k) {
            const glm::vec3 corner = {k & 1, k >> 1 & 1, k >> 2};
            const glm::vec3 w = glm::mix(1.0f - f, f, corner);
            sum += w.x * w.y * w.z * calc::terrain_density((cell + corner) * Constants::BASE_VOXEL, seed);
        }
        return sum;
    }

    /** Every cave biome is found, has the things it is made of, all rooted in the rock, and the shares always make up 1. */
    void testCaveBiomes() {
        constexpr uint32_t SEED = 3806370;
        constexpr std::array WANTED = {CaveSpecies::STALACTITE, CaveSpecies::BOULDER, CaveSpecies::CRYSTAL, CaveSpecies::BASALT_COLUMNS,
                                       CaveSpecies::BOULDER, CaveSpecies::STALAGMITE, CaveSpecies::MUSHROOM, CaveSpecies::ICICLE, CaveSpecies::TIMBER_FRAME};
        std::array<uint32_t, WANTED.size()> counts = {}, loose = {}, walls = {};
        std::array<char, WANTED.size()> found = {}, whole = {};
        {
            std::vector<std::jthread> threads;
            for (size_t b = 0; b < WANTED.size(); ++b) {
                threads.emplace_back([&, b] {
                    const auto begin = std::chrono::steady_clock::now();
                    const auto spot = findCaveBiomeSpot(SEED, {0.0f, 0.0f}, static_cast<CaveBiome>(b), 1.7f);
                    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
                    found[b] = spot.has_value();
                    if (!spot) return;
                    const glm::vec2 xz = {spot->eye.x, spot->eye.z};
                    const float ground = calc::terrain_column(xz, SEED).height;
                    const CaveShares there = climate::cave_shares(spot->eye, ground - static_cast<float>(spot->eye.y),
                                                                  climate::cave_surroundings(climate::climate_column(xz, SEED), ground), SEED);
                    float sum = 0.0f;
                    for (const float share: there.shares) sum += share;
                    whole[b] = std::abs(sum - 1.0f) < 1e-4f && there.shares[b] > 0.5f;
                    if (!whole[b]) std::printf("       %s: sum %.4f, share %.2f\n", CAVE_BIOME_NAMES[b], sum, there.shares[b]);
                    const glm::ivec3 cell = glm::ivec3(glm::floor(glm::vec3(spot->eye) / CAVE_CELL));
                    size_t objects = 0;
                    for (uint32_t k = 0; k < 27; ++k) {
                        for (const CaveObject &o: placeCaveObjects(SEED, cell + glm::ivec3(k % 3, k / 3 % 3, k / 9) - 1)) {
                            ++objects;
                            counts[b] += o.kind == WANTED[b];
                            walls[b] += o.kind == CaveSpecies::WALL_CRYSTAL;
                            loose[b] += drawnDensity(glm::vec3(o.position), SEED) < -LOOSE;
                        }
                    }
                    std::printf("       %-15s (%.0f, %.0f, %.0f) %.0f m deep, %zu objects, %.1f s\n", CAVE_BIOME_NAMES[b], spot->eye.x, spot->eye.y,
                                spot->eye.z, ground - spot->eye.y, objects, seconds);
                });
            }
        }

        // from other places and in other worlds: always below the ground, in the right kind of cave
        std::atomic<uint32_t> wrong = 0, missing = 0;
        {
            std::atomic<uint32_t> next = 0;
            std::vector<std::jthread> threads;
            for (uint32_t t = 0; t < std::clamp(std::thread::hardware_concurrency(), 1u, 8u); ++t) {
                threads.emplace_back([&] {
                    for (uint32_t i = next++; i < 108; i = next++) {
                        const auto target = static_cast<CaveBiome>(i % 9);
                        const uint32_t seed = std::array{3806370u, 1337u, 81993u}[i / 9 % 3];
                        const glm::vec2 near = {13480.0f + 5300.0f * static_cast<float>(i / 27), 26200.0f - 7100.0f * static_cast<float>(i / 27)};
                        const auto spot = findCaveBiomeSpot(seed, near, target, 1.7f);
                        if (!spot) {
                            ++missing;
                            continue;
                        }
                        const glm::vec3 p = spot->eye;
                        const float ground = calc::surface_height(p.x, p.z, seed);
                        const CaveShares there = climate::cave_shares(p, ground - p.y, climate::cave_surroundings(climate::climate_column({p.x, p.z}, seed), ground), seed);
                        const float floor = calc::floor_below(p.x, p.y, p.z, seed, 5.0f);
                        wrong += !(ground - p.y > 30.0f && lowestGround(seed, {p.x, p.z}, 30.0f) - p.y > 20.0f && there[target] > 0.6f && std::abs(p.y - floor - 1.7f) < 0.1f);
                    }
                });
            }
        }
        std::printf("       108 searches: %u without a result, %u wrong\n", missing.load(), wrong.load());
        check(missing == 0 && wrong == 0, "the way into the caves leads below the ground, into the right kind");
        for (size_t b = 0; b < WANTED.size(); ++b) {
            if (counts[b] < 5 || loose[b] > 0) std::printf("       %s: %u wanted, %u loose\n", CAVE_BIOME_NAMES[b], counts[b], loose[b]);
        }
        check(std::ranges::count(found, 0) == 0, "every cave biome is found");
        check(std::ranges::count(whole, 0) == 0, "the shares make up 1, most of it where it was found");
        check(std::ranges::all_of(counts, [](const uint32_t n) { return n >= 5; }), "the caves hold what they are made of");
        check(std::ranges::all_of(loose, [](const uint32_t n) { return n == 0; }), "everything in the caves is rooted");
        std::printf("       %u crystals on the walls around the crystal cave\n", walls[static_cast<size_t>(CaveBiome::CRYSTAL)]);
        check(walls[static_cast<size_t>(CaveBiome::CRYSTAL)] >= 20, "crystals grow out of the walls");
    }

    /** The border between two zones is about 1 km wide, and the ground has no steps where the relief of a zone begins. */
    void testBorders() {
        std::vector<float> widths;
        float largest = 0.0f;
        for (uint32_t line = 0; line < 12; ++line) {
            const float z = static_cast<float>(line) * 23000.0f - 130000.0f;
            constexpr float STEP = 20.0f;
            uint32_t mixed = 0;
            for (uint32_t i = 0; i < 8000; ++i) {
                const glm::vec2 xz = {static_cast<float>(i) * STEP - 80000.0f, z};
                const climate::Zone zone = climate::zone_at(xz, 1337);
                if (zone.blend > 0.0f) {
                    ++mixed;
                } else {
                    if (mixed > 0) widths.push_back(static_cast<float>(mixed) * STEP);
                    mixed = 0;
                }
                if (i % 8 == 0) {
                    const calc::ZoneGround here = calc::zone_ground(xz, 1337), next = calc::zone_ground(xz + glm::vec2(4.0f, 0.0f), 1337);
                    largest = std::max(largest, std::abs(here.fade - next.fade));
                }
            }
        }
        std::ranges::sort(widths);
        const float median = widths.empty() ? 0.0f : widths[widths.size() / 2];
        std::printf("       %zu borders, median width %.0f m\n", widths.size(), median);
        check(median > 700.0f && median < 1700.0f, "a border is about 1 km wide");
        check(largest < 0.02f, "the relief of the zones begins gently");
    }

    /** One storm in three periods, no jumps, and waves of about 15 m that shallow water breaks. */
    void testWeather() {
        using Weather = WeatherCycle::Choice;
        constexpr float STEP = 0.25f;

        // over the land: how often there is which weather, and that it differs from place to place
        uint32_t moist = 0, dry = 0, clouds = 0, rain = 0, storm = 0, dryBad = 0, differs = 0;
        for (const uint32_t seed: {1337u, 3806370u, 7u}) {
            for (uint32_t i = 0; i < 20000; ++i) {
                const glm::vec2 xz = {static_cast<float>(i % 200) * 7100.0f - 700000.0f, static_cast<float>(i / 200) * 13700.0f - 700000.0f};
                const double time = 137.0 * (i % 97);
                const float humidity = calc::climate_humidity(xz, seed), level = WeatherCycle::levelAt(xz, time, seed, Weather::CYCLE);
                if (humidity < 0.2f) {
                    ++dry;
                    dryBad += level > 0.0f || WeatherCycle::rainAt(xz, humidity, static_cast<float>(time), seed, level) > 0.0f;
                } else if (humidity > 0.4f) {
                    ++moist;
                    clouds += level > 0.12f;
                    rain += level > 0.4f;
                    storm += level > 0.8f;
                    differs += std::abs(WeatherCycle::levelAt(xz + glm::vec2(50000.0f, 0.0f), time, seed, Weather::CYCLE) - level) > 0.3f;
                }
            }
        }
        const auto percent = [&](const uint32_t count) { return 100.0 * count / moist; };
        std::printf("       moist land: %.0f %% bad weather, %.0f %% at least rain, %.0f %% storm; %.0f %% differ 50 km away; dry: %u of %u\n",
                    percent(clouds), percent(rain), percent(storm), percent(differs), dryBad, dry);
        check(percent(clouds) > 25 && percent(clouds) < 55 && percent(storm) > 4 && percent(storm) < 20, "fair weather most of the time, seldom a storm");
        check(percent(differs) > 20, "50 km away the weather may be another one");
        check(dry > 1000 && dryBad == 0, "no rain and no storm in the deserts");

        // the mountains: rain where the wind climbs them, dry land behind them, seen over all of the time
        std::array<int32_t, 2> places = {}, wet = {}, arid = {};
        bool floods = false;
        for (int32_t i = 0; i < 12000; ++i) {
            const glm::vec2 xz = {static_cast<float>(i % 110 - 55) * 14300.0f, static_cast<float>(i / 110 - 55) * 14300.0f};
            const float change = calc::mountain_humidity(xz, 1337);
            if (std::abs(change) < 0.25f) continue;
            const size_t side = change > 0.0f ? 0 : 1;
            const float humidity = calc::climate_humidity(xz, 1337), level = WeatherCycle::levelAt(xz, 137.0 * (i % 97), 1337, Weather::CYCLE);
            ++places[side];
            wet[side] += level > 0.4f;
            arid[side] += humidity < 0.2f;

            // the ground there has the same humidity
            floods = floods || (level > 0.4f && climate::humidity(xz, 1337) < 0.2f);
        }
        const auto share = [&](const std::array<int32_t, 2> &count, const size_t side) { return 100.0 * count[side] / std::max(places[side], 1); };
        std::printf("       before the mountains: rain %.0f %%, arid %.0f %%; behind them: rain %.0f %%, arid %.0f %%\n", share(wet, 0), share(arid, 0), share(wet, 1), share(arid, 1));
        check(places[0] > 100 && places[1] > 100 && share(wet, 0) > 3.0 * share(wet, 1) && share(arid, 1) > 4.0 * share(arid, 0), "it rains before the mountains and is dry behind them");
        check(!floods, "no flood in a desert");
        check(Lightning::cloudLift({0.0f, 0.0f}, 1337) == 0.0f && Lightning::cloudLift({-462433.0f, -163944.0f}, 1337) > 3000.0f, "the clouds lie higher over a plateau");

        bool steady = true, calm = true;
        float highest = 0;
        for (const uint32_t seed: {1337u, 7u}) {
            WeatherCycle weather;
            weather.update(0.0f, 0.0, seed, Weather::CYCLE, {});
            float level = weather.getLevel(), sea = weather.getSea();
            for (uint32_t i = 1; i < 8000; ++i) {
                // someone who flies at 100 m/s
                weather.update(STEP, i * STEP, seed, Weather::CYCLE, {25.0f * static_cast<float>(i), 0.0f});
                steady = steady && std::abs(weather.getLevel() - level) < 0.02f && std::abs(weather.getSea() - sea) < 0.01f;
                level = weather.getLevel();
                sea = weather.getSea();
            }
            weather.reset();
            weather.update(STEP, 0.0, seed, Weather::STORM, {});
            highest = std::max(highest, weather.getSea());
            weather.reset();
            weather.update(STEP, 0.0, seed, Weather::NATURAL, {});
            calm = calm && weather.getLevel() == 0.0f && weather.getSea() == 0.0f;
        }

        // m between the highest and the lowest water at a place
        const auto range = [](const float depth, const float sea) {
            float low = 0, high = 0;
            for (uint32_t i = 0; i < 2400; ++i) {
                const float y = calc::sea_height({300.0f, -80.0f}, 0.25f * static_cast<float>(i), depth, sea);
                low = std::min(low, y);
                high = std::max(high, y);
            }
            return high - low;
        };
        check(calm && highest == 1.0f, "the options force fair weather and a storm");
        check(steady, "the weather and the sea change without jumps");
        check(range(200.0f, 1.0f) > 13.0f && range(200.0f, 1.0f) < 19.0f, "waves of about 15 m in a storm");
        check(range(200.0f, 0.0f) < 1.5f, "low waves in fair weather");
        check(range(6.0f, 1.0f) < 6.0f, "shallow water lowers the waves");
    }

    /** Rivers join instead of crossing each other: only one in some hundred kilometres still does. */
    void testCrossings() {
        uint32_t crossings = 0;
        float length = 0.0f;
        for (const uint32_t seed: {1337u, 3806370u}) {
            for (uint32_t k = 0; k < 9; ++k) {
                const glm::ivec2 place = glm::ivec2(k % 3, k / 3) - 1;
                const glm::vec2 corner = glm::vec2(place) * calc::WATER_TILE;
                const std::vector<calc::ChannelSegment> &segments = calc::water_tile(place, seed).segments;
                const auto side = [](const glm::vec2 a, const glm::vec2 b, const glm::vec2 p) { return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x) > 0.0f; };

                // m to the nearer end of the channel
                std::vector<float> toEnd(segments.size(), 1e9f);
                float along = 0.0f;
                for (size_t i = 0; i < segments.size(); ++i) {
                    along = i > 0 && segments[i - 1].channel == segments[i].channel ? along + glm::distance(segments[i - 1].from, segments[i - 1].to) : 0.0f;
                    toEnd[i] = along;
                }
                for (size_t i = segments.size(); i-- > 0;) {
                    along = i + 1 < segments.size() && segments[i + 1].channel == segments[i].channel ? along + glm::distance(segments[i + 1].from, segments[i + 1].to) : 0.0f;
                    toEnd[i] = std::min(toEnd[i], along);
                }
                for (size_t i = 0; i < segments.size(); ++i) {
                    const calc::ChannelSegment &a = segments[i];
                    const glm::vec2 inside = 0.5f * (a.from + a.to) - corner;
                    if (std::min(inside.x, inside.y) < 0.0f || std::max(inside.x, inside.y) >= calc::WATER_TILE) continue;
                    length += glm::distance(a.from, a.to);
                    for (size_t j = 0; j < segments.size(); ++j) {
                        const calc::ChannelSegment &b = segments[j];
                        const bool pair = a.channel < b.channel && std::min(toEnd[i], toEnd[j]) > 100.0f;
                        crossings += pair && side(a.from, a.to, b.from) != side(a.from, a.to, b.to) && side(b.from, b.to, a.from) != side(b.from, b.to, a.to);
                    }
                }
            }
        }
        std::printf("       %u crossings in %.0f km of rivers\n", crossings, length / 1000.0f);
        check(static_cast<float>(crossings) * 250000.0f < length, "rivers do not cross");
    }

    /**
     * The streams of a few tiles: every one runs on into the next, into a lake or into the sea, never upward, and has water all
     * along its bed.
     */
    void testRivers() {
        bool down = true, onward = true, joined = true;
        uint32_t streams = 0, points = 0, dry = 0, fromLakes = 0, hanging = 0, standing = 0, pits = 0;

        // a doline with a pit below it
        const auto openBelow = [](const glm::vec2 at, const uint32_t seed) {
            const calc::TerrainColumn column = calc::terrain_column(at, seed);
            return std::ranges::all_of(std::array{4.0f, 10.0f, 20.0f, 35.0f}, [&](const float deep) {
                return calc::terrain_density(column, column.height - deep, seed) < 0.0f;
            });
        };

        // the last ones: four rivers meet in a deep valley, and the deep sea drowns the edge of the land
        const std::array<std::pair<uint32_t, glm::ivec2>, 6> places = {{{1337u, {0, 0}}, {3806370u, {0, 0}}, {1u, {0, 0}}, {7u, {0, 0}}, {1337u, {6, -12}}, {1337u, {3, 5}}}};
        for (const auto &[seed, place]: places) {
            const glm::vec2 corner = glm::vec2(place) * calc::WATER_TILE;
            const calc::WaterTile &tile = calc::water_tile(place, seed);
            const auto inLake = [&](const glm::vec2 at) {
                return std::ranges::any_of(tile.lakes, [&](const calc::Lake &lake) { return glm::distance(at, lake.centre) < lake.radius; });
            };
            const auto runsOn = [&](const calc::ChannelSegment &piece) {
                return std::ranges::any_of(tile.segments, [&](const calc::ChannelSegment &other) {
                    const calc::ChannelPoint there = calc::nearest_on(other, piece.to);
                    return other.channel != piece.channel && there.t < 8.0f && there.level <= piece.level.y + 1.0f;
                });
            };
            const auto inside = [corner](const glm::vec2 world) {
                const glm::vec2 at = world - corner;
                return std::min(at.x, at.y) > 1000.0f && std::max(at.x, at.y) < calc::WATER_TILE - 1000.0f;
            };
            for (const calc::Lake &lake: tile.lakes) pits += openBelow(lake.centre, seed);
            for (size_t i = 0; i < tile.segments.size(); ++i) {
                const calc::ChannelSegment &segment = tile.segments[i];
                down = down && segment.level.y <= segment.level.x + 0.01f;
                if (!inside(segment.from) || !inside(segment.to)) continue;
                const bool first = i == 0 || tile.segments[i - 1].channel != segment.channel;
                const bool last = i + 1 == tile.segments.size() || tile.segments[i + 1].channel != segment.channel;
                streams += first;
                fromLakes += first && inLake(segment.from);
                if (!last) joined = joined && tile.segments[i + 1].from == segment.to && tile.segments[i + 1].level.x <= segment.level.y + 0.01f;
                float mountain;
                calc::InlandWater water;
                const bool sea = last && calc::base_height_water(segment.to, seed, &mountain, water) < 0.0f;
                if (last) onward = onward && (sea || inLake(segment.to) || runsOn(segment));

                // the middle of the piece in the world; behind a lip it may lie in the falling water
                glm::vec2 at = 0.5f * (segment.from + segment.to);
                for (uint32_t k = 0; k < 6; ++k) at = 0.5f * (segment.from + segment.to) - calc::channel_warp(at, seed);
                const float land = calc::base_height_dry(at, seed, &mountain);
                if (segment.halfWidth.x < 1.6f || land < 1.0f) continue;
                standing += 0.5f * (segment.level.x + segment.level.y) > land + 3.0f;
                const float bed = calc::base_height_water(at, seed, &mountain, water);
                ++points;
                pits += openBelow(at, seed);
                dry += bed > 0.0f && (water.weight < 0.5f || water.level < bed);

                // not in the falling water: never higher above the ground than the river is deep
                const bool falls = segment.lip.x * segment.lip.y <= 0.0f || std::min(std::abs(segment.lip.x), std::abs(segment.lip.y)) < 40.0f;
                hanging += !falls && water.kind == calc::InlandWater::RIVER && water.weight > 0.0f && water.level - bed > 4.0f + 0.14f * segment.halfWidth.y;
            }
        }
        std::printf("       %u streams, %u of them from lakes, %u of %u points dry, at %u the water hangs in the air, at %u it stands above the land\n", streams, fromLakes, dry, points, hanging, standing);
        check(streams > 200 && fromLakes > 40, "streams that start in lakes");
        check(down, "no river runs upward");
        check(joined, "a river is not interrupted");
        check(onward, "a river ends in another one, in a lake or in the sea");
        check(dry * 300 < points, "water all along the rivers");
        check(hanging == 0, "no water hangs in the air");
        check(standing * 200 < points, "the rivers run in the low ground, not on banks above it");

        check(pits == 0, "no pit under a river or a lake");
        const auto cenote = findCenote(1337, {0.0f, 0.0f});
        check(cenote && openBelow({cenote->lookAt.x, cenote->lookAt.z}, 1337), "pits elsewhere are still open");
    }

    /** Where the deep sea has drowned the edge of the land no river runs on in the air: it ends at the shore. */
    void testRiverMouths() {
        constexpr uint32_t SEED = 1337;
        constexpr float STEP = 50.0f;
        constexpr glm::vec2 CORNER = {70000.0f, 130000.0f};
        uint32_t drowned = 0, wet = 0, hanging = 0;
        for (uint32_t i = 0; i < 180 * 180; ++i) {
            const glm::vec2 at = CORNER + STEP * glm::vec2(i % 180, i / 180);
            const calc::Continent continent = calc::continent(at, SEED);
            if (calc::drowned_share(continent) <= 0.0f || calc::dry_land(at, continent, SEED).height < 2.0f) continue;
            const calc::TerrainColumn column = calc::terrain_column(at, SEED);
            drowned += column.height < -3.0f;
            if ((column.water.kind != calc::InlandWater::RIVER && column.water.kind != calc::InlandWater::LAKE) || column.water.weight <= 0.0f) continue;
            ++wet;
            hanging += column.height < -3.0f && column.water.level > 0.5f;
        }
        std::printf("       %u places where land lies under the sea, %u with a river near them, at %u the river hangs over the sea\n", drowned, wet, hanging);
        check(drowned > 1000 && wet > 100, "the deep sea drowns land with rivers");
        check(hanging == 0, "no river runs on over the sea");
    }

    /** The rivers fall over their steps and have water above and below them. */
    void testWaterfalls() {
        bool found = true, same = true;
        uint32_t falls = 0, wide = 0, wet = 0;
        for (const uint32_t seed: {1337u, 3806370u, 1u, 7u}) {
            const auto nearest = nearestWaterfall(seed, {0.0f, 0.0f}, 80000.0f);
            found = found && nearest && findWaterfall(seed, {0.0f, 0.0f}, 1.7f);
            if (!nearest) continue;
            const std::vector<Waterfall> around = waterfallsNear(seed, nearest->lip, 4000.0f);
            falls += static_cast<uint32_t>(around.size());
            for (const Waterfall &fall: around) {
                // the search from elsewhere finds the same ones
                const std::vector<Waterfall> again = waterfallsNear(seed, fall.lip + glm::vec2(310.0f, -170.0f), 360.0f);
                same = same && std::ranges::any_of(again, [&](const Waterfall &other) { return glm::distance(other.lip, fall.lip) < 0.1f; });
                const calc::TerrainColumn above = calc::terrain_column(fall.lip + fall.upstream * 9.0f, seed);
                const calc::TerrainColumn below = calc::terrain_column(fall.lip - fall.upstream * (calc::fall_reach(fall.drop()) + 10.0f), seed);

                // the narrow streams wind: these points may lie beside them; a few of the others bend, too
                if (fall.halfWidth < 4.0f) continue;
                ++wide;
                wet += above.height < fall.upper && below.height < fall.lower && std::abs(above.water.level - below.water.level) > 0.9f * fall.drop();
            }
        }
        std::printf("       %u waterfalls around the nearest ones, %u of %u with water above and below\n", falls, wet, wide);
        check(found, "every seed has a waterfall and a place to look at it");
        check(same, "a waterfall does not depend on where the search starts");
        check(wide > 10 && wet * 10 > wide * 8, "water above and below the falls");
    }

    /** Waits until all herds around a place are born, however busy the computer is. */
    void settle(Herds &herds, const uint32_t seed, const glm::dvec3 &camera) {
        const auto start = std::chrono::steady_clock::now();
        do {
            herds.update(1.0f / 60.0f, seed, {.camera = camera, .speed = 0, .sun = 0.6f});
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        } while (!herds.isSettled() && std::chrono::steady_clock::now() - start < std::chrono::seconds(60));
    }

    /** Herds, flocks and schools live where they belong. */
    void testWildlife() {
        constexpr uint32_t SEED = 1337;
        constexpr float FRAME = 1.0f / 30.0f;
        size_t beasts = 0, birds = 0, fish = 0;
        bool placed = true, sorted = true, bounded = true;
        double slowest = 0, sum = 0;
        uint32_t updates = 0;

        // tundra, temperate forest, reef, savanna
        for (const glm::vec2 place: {glm::vec2(97685.0f, -56451.0f), glm::vec2(142248.0f, -63971.0f), glm::vec2(151292.0f, -30633.0f), glm::vec2(132214.0f, 64475.0f)}) {
            Wildlife wildlife;
            const glm::dvec3 camera = {place.x, calc::surface_height(place.x, place.y, SEED) + 2.0, place.y};
            for (uint32_t i = 0; i < 1800; ++i) {
                // as long as a frame: the groups are born in the background
                if (i < 220) std::this_thread::sleep_for(std::chrono::milliseconds(12));
                const auto start = std::chrono::steady_clock::now();
                wildlife.update(FRAME, 1000.0 + FRAME * i, SEED, {.camera = camera});
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
                slowest = std::max(slowest, ms);
                sum += ms;
                ++updates;
                const auto &animals = wildlife.getAnimals();
                sorted = sorted && std::ranges::is_sorted(animals, {}, &Animal::kind);
                if (i % 60 == 59) {
                    for (const Beast &beast: wildlife.getHerds().getBeasts()) {
                        const float ground = calc::surface_height(static_cast<float>(beast.at.x), static_cast<float>(beast.at.z), SEED);

                        // it stands on the mean of the ground under its feet, which lie far apart below the large ones
                        const float off = std::abs(static_cast<float>(beast.at.y) - ground);
                        // and those far away look at the ground only every 2 m
                        const double away = glm::distance(beast.at, camera);
                        const bool stands = off < 0.9f + 0.35f * planOf(beast.mammal).pelvis.y + (away > 250.0 ? 0.8f : 0.0f) && ground > -0.5f;
                        if (!stands) std::printf("       %s is %.2f m off the ground, %.0f m away\n", planOf(beast.mammal).name.data(), off, away);
                        placed = placed && stands;
                        bounded = bounded && std::isfinite(beast.at.x + beast.yaw + beast.phase + beast.slope + beast.look) && beast.speed < 20.0f && beast.head > -0.01f && beast.head < 1.01f;
                    }
                    for (const Animal &animal: animals) {
                        const float ground = calc::surface_height(static_cast<float>(animal.at.x), static_cast<float>(animal.at.z), SEED);
                        const auto above = static_cast<float>(animal.at.y - ground);
                        bounded = bounded && std::isfinite(animal.at.x + animal.yaw + animal.roll + animal.phase) && animal.effort >= 0.0f && animal.effort <= 1.0f;
                        const bool swims = animal.kind == AnimalKind::BIRD ? above > 3.0f : animal.kind != AnimalKind::FISH ? above > 0.0f && above < 6.0f : above > -0.5f && animal.at.y < -0.5;
                        if (!swims) std::printf("       kind %u is %.2f m above the ground at %.2f m\n", static_cast<uint32_t>(animal.kind), above, animal.at.y);
                        placed = placed && swims;
                    }
                }
            }
            const auto &animals = wildlife.getAnimals();
            const auto count = [&](const AnimalKind kind) { return static_cast<size_t>(std::ranges::count(animals, kind, &Animal::kind)); };
            std::array<uint32_t, MAMMALS> kinds = {};
            for (const Beast &beast: wildlife.getHerds().getBeasts()) ++kinds[static_cast<size_t>(beast.mammal)];
            std::printf("       at %.0f, %.0f:", place.x, place.y);
            for (size_t i = 0; i < MAMMALS; ++i) {
                if (kinds[i] > 0) std::printf(" %u %s", kinds[i], planOf(static_cast<Mammal>(i)).name.data());
            }
            std::printf("\n");
            beasts += wildlife.getHerds().getBeasts().size();
            birds += count(AnimalKind::BIRD);
            fish += count(AnimalKind::FISH);
            bounded = bounded && wildlife.getHerds().getBeasts().size() <= Herds::MAX_BEASTS && count(AnimalKind::BIRD) <= Wildlife::MAX_BIRDS && count(AnimalKind::FISH) <= Wildlife::MAX_FISH;
        }
        std::printf("       %zu mammals, %zu birds, %zu fish at four places; an update takes %.2f ms, at most %.1f\n", beasts, birds, fish, sum / updates, slowest);
        check(beasts > 0 && birds > 0 && fish > 0, "mammals, birds and fish live in the wild");
        check(placed, "mammals walk on dry ground, birds fly above it, fish swim between the bed and the waves");
        check(sorted && bounded, "animals are sorted by kind, few enough and move by finite numbers");
    }

    /** Who comes running drives a herd away, who stays far away does not. */
    void testFlight() {
        constexpr uint32_t SEED = 1337;
        constexpr float FRAME = 1.0f / 30.0f;
        Herds herds;
        glm::dvec3 camera = {97685.0, 0.0, -56451.0};
        camera.y = calc::surface_height(97685.0f, -56451.0f, SEED) + 1.7;
        settle(herds, SEED, camera);
        const auto shy = std::ranges::find_if(herds.getBeasts(), [](const Beast &beast) { return beast.mammal == Mammal::REINDEER; });
        check(shy != herds.getBeasts().end(), "reindeer live in the tundra");
        if (shy == herds.getBeasts().end()) return;
        const Beast one = *shy;
        const auto nearest = [&](const glm::dvec3 &from) {
            double least = 1e9;
            for (const Beast &beast: herds.getBeasts()) {
                // these never change: only the one that was startled, other herds may be near
                if (beast.luck == one.luck && beast.scale == one.scale) least = std::min(least, glm::distance(beast.at, from));
            }
            return least;
        };
        const glm::dvec3 beside = one.at + glm::dvec3(12.0, 1.7, 0.0);
        const double before = nearest(beside);
        size_t steps = 0, cries = 0;
        for (uint32_t i = 0; i < 150; ++i) {
            herds.update(FRAME, SEED, {.camera = beside, .speed = 9.0f});
            steps += herds.getFootfalls().size();
            cries += herds.getCries().size();
        }
        std::printf("       the herd is %.0f m away, 5 s later %.0f m, %zu steps, %zu cries\n", before, nearest(beside), steps, cries);
        check(nearest(beside) > before + 12.0 && steps > 10 && cries > 0, "a herd cries out, flees and leaves tracks");

        // the same person in the debug mode: as if it had not come
        Herds calm;
        settle(calm, SEED, camera);
        double farthest = 0.0;
        for (uint32_t i = 0; i < 150; ++i) {
            calm.update(FRAME, SEED, {.camera = beside, .speed = 9.0f, .frightens = false});
            double least = 1e9;
            for (const Beast &beast: calm.getBeasts()) {
                if (beast.luck == one.luck && beast.scale == one.scale) least = std::min(least, glm::distance(beast.at, beside));
            }
            farthest = std::max(farthest, least);
        }
        check(farthest < before + 8.0, "nobody flees from who looks around in the debug mode");
        herds.clear();
        herds.update(FRAME, SEED + 1, {.camera = beside});
        check(herds.getBeasts().empty(), "another world has other animals");
    }

    /** The young are smaller than the grown, and even a calf of an elephant looks down on a person. */
    void testStature() {
        bool ordered = true;
        for (size_t i = 0; i < MAMMALS; ++i) {
            const auto mammal = static_cast<Mammal>(i);
            const float male = Herds::scaleOf(mammal, true, false, 0.5f), female = Herds::scaleOf(mammal, false, false, 0.5f);
            const bool right = male >= female && Herds::scaleOf(mammal, false, false, 0.0f) > Herds::scaleOf(mammal, false, true, 1.0f) && male < 1.25f;
            if (!right) std::printf("       %s: %.2f, %.2f\n", planOf(mammal).name.data(), male, female);
            ordered = ordered && right;
        }
        check(ordered, "bulls are the largest and calves the smallest of their kind");

        // m, of the back
        const auto back = [](const bool male, const bool young, const float luck) {
            float top = 0;
            for (const Flesh::Node &node: planOf(Mammal::ELEPHANT).spine) top = std::max(top, node.at.y + node.high);
            return top * Herds::scaleOf(Mammal::ELEPHANT, male, young, luck);
        };
        std::printf("       elephants: calves %.2f - %.2f m, cows %.2f - %.2f m, bulls %.2f - %.2f m\n", back(false, true, 0), back(false, true, 1), back(false, false, 0),
                    back(false, false, 1), back(true, false, 0), back(true, false, 1));
        check(back(false, true, 0) > 1.85f && back(false, false, 0) > 2.4f && back(true, false, 0) > 3.0f && back(true, false, 1) < 4.0f, "elephants are as high as real ones");
        check(audio::isCall(audio::SoundKey::TRUMPET) && audio::isCall(audio::SoundKey::SONG) && !audio::isCall(audio::SoundKey::HOOF) &&
                      !audio::isCall(audio::SoundKey::PAD) && !audio::isCall(audio::SoundKey::STEP) && !audio::isCall(audio::SoundKey::THUNDER),
              "calls are told from steps and thunder");
        check(audio::isFootstep(audio::SoundKey::STEP) && audio::isFootstep(audio::SoundKey::HOOF) && audio::isFootstep(audio::SoundKey::PAD) &&
                      audio::isFootstep(audio::SoundKey::CLICK) && !audio::isFootstep(audio::SoundKey::SPLASH) &&
                      !audio::isFootstep(audio::SoundKey::TRUMPET),
              "steps are told from splashes and calls");
    }

    /** Feet reach the ground and stay on it, no knee touches it, and the mouth reaches the grass. */
    void testMammals() {
        bool grounded = true, natural = true, grazes = true, still = true;
        for (size_t i = 0; i < MAMMALS; ++i) {
            const MammalPlan &plan = planOf(static_cast<Mammal>(i));
            const MammalRig rig(plan);
            for (const GaitPlan &gait: plan.gaits) {
                MammalRig::Strain strain;
                float slip = 0, hangs = 0;
                constexpr float STEP = 1.0f / 200.0f;
                const GaitPlan used = MammalRig::gaitAt(plan, gait.speed);
                for (uint32_t k = 0; k < 200; ++k) {
                    const float phase = STEP * static_cast<float>(k);
                    const MammalRig::Pose now = rig.pose({.phase = phase, .speed = gait.speed}, &strain), next = rig.pose({.phase = phase + STEP, .speed = gait.speed});
                    for (const bool hind: {false, true}) {
                        // a foot on the ground goes back as fast as the body goes on; later the heel comes up
                        const float since = phase - used.starts[hind ? 2 : 0], within = since - std::floor(since);
                        const bool stands = within > 0.05f * used.duty && within < 0.5f * used.duty - STEP;
                        const glm::vec3 toe = (hind ? plan.hind : plan.fore).joints.back().at;
                        const auto bone = static_cast<size_t>(hind ? Bone::HIND_HOOF : Bone::FORE_HOOF);
                        if (stands) {
                            slip = std::max(slip, std::abs(next[bone](toe).z - now[bone](toe).z + STEP * used.stride));
                            hangs = std::max(hangs, std::abs(now[bone](toe).y - toe.y));
                        }
                    }
                }
                const float leg = plan.hind.joints.front().at.y;
                const bool stands = hangs < 0.04f * leg && slip < 0.03f * leg;
                grounded = grounded && stands;
                natural = natural && strain.lowest > 0.0f;
                if (!stands || strain.lowest <= 0.0f) {
                    std::printf("       %s at %.1f m/s: feet %.3f m off the ground, slip %.3f m, lowest knee %.2f m\n", plan.name.data(), gait.speed, hangs, slip, strain.lowest);
                }
            }
            const MammalRig::Pose eats = rig.pose({.head = 1.0f}), stands = rig.pose({});
            const float mouth = eats[static_cast<size_t>(Bone::HEAD)](plan.muzzle()).y;
            if (plan.trunk.empty() && plan.reach.browse == 0.0f) grazes = grazes && mouth > 0.0f && mouth < 0.12f * plan.poll.y + 0.03f;
            still = still && std::abs(stands[static_cast<size_t>(Bone::HIND_HOOF)](plan.hind.joints.back().at).y - plan.hind.joints.back().at.y) < 0.02f;
        }
        check(grounded, "the feet of all mammals reach the ground and do not slide on it");
        check(natural, "no knee touches the ground");
        check(grazes && still, "the mouth of the grazing ones reaches the grass, standing feet stay where they are");
    }

    void testFootsteps() {
        constexpr float FRAME = 1.0f / 60.0f;
        const auto stepsAt = [](const double speed, const double interval) {
            Footsteps walker;
            int32_t steps = 0, lefts = 0, heard = 0;
            for (uint32_t i = 0; i < 600; ++i) {
                if (const auto step = walker.update({0.0, 0.0, speed * FRAME * i}, 1.0f, true, interval, FRAME)) {
                    ++steps;
                    heard += step->heard ? 1 : 0;
                    lefts += step->left ? 1 : 0;

                    // the left foot is on the left: toward +x when one walks along +z
                    if (std::abs(step->yaw) > 1e-3f || (step->at.x > 0.0) != step->left) steps = -10000;
                }
            }
            return std::abs(2 * lefts - steps) <= 1 ? glm::ivec2(steps, heard) : glm::ivec2(-1);
        };
        const auto [sneaking, sneakingHeard] = std::pair(stepsAt(1.8, STROLL.interval).x, stepsAt(1.8, STROLL.interval).y);
        const auto [walking, walkingHeard] = std::pair(stepsAt(6.0, WALK.interval).x, stepsAt(6.0, WALK.interval).y);
        const auto [sprinting, sprintingHeard] = std::pair(stepsAt(9.0, RUN.interval).x, stepsAt(9.0, RUN.interval).y);
        std::printf("       heard in 10 s: %d sneaking, %d walking, %d sprinting\n", sneakingHeard, walkingHeard, sprintingHeard);
        check(std::abs(sneakingHeard - 20) <= 1 && std::abs(walkingHeard - 30) <= 1 && std::abs(sprintingHeard - 40) <= 1, "a step is heard every 0.5, 0.33 and 0.25 s");
        std::printf("       steps in 10 s: %d sneaking, %d walking, %d sprinting\n", sneaking, walking, sprinting);
        check(sneaking > 15 && walking > sneaking && sprinting > walking && sprinting < 80, "one steps faster when one walks faster");

        Footsteps jumper;
        jumper.update({0.0, 0.0, 0.0}, 0.0f, true, WALK.interval, FRAME);
        const bool still = !jumper.update({0.0, 0.0, 0.0}, 0.0f, true, WALK.interval, FRAME);
        const bool flying = !jumper.update({0.0, 1.0, 3.0}, 0.0f, false, WALK.interval, FRAME);
        const bool landed = jumper.update({0.0, 0.0, 3.1}, 0.0f, true, WALK.interval, FRAME).has_value();
        const bool teleported = !jumper.update({9000.0, 0.0, 0.0}, 0.0f, true, WALK.interval, FRAME);
        check(still && flying && landed && teleported, "no steps while standing, in the air and by a teleport, one on landing");
    }

    /** Feet splash where the shaders draw shallow water: in the hollows after rain, in rivers, but on no dry ground. */
    void testPuddles() {
        constexpr uint32_t SEED = 1337;
        uint32_t land = 0, wet = 0, dry = 0;
        for (uint32_t i = 0; i < 4000; ++i) {
            const glm::vec2 xz = {900.0f * static_cast<float>(i % 40), 700.0f * static_cast<float>(i / 40)};
            const float height = calc::surface_height(xz.x, xz.y, SEED);
            const calc::InlandWater water = calc::terrain_column(xz, SEED).water;
            const BiomeSample sample = climate::sample(xz, height, 1.0f, SEED);
            const bool swamp = sample.primary == Biome::SWAMP || sample.primary == Biome::PEAT_BOG || sample.primary == Biome::MANGROVE;
            if (height < 1.0f || water.kind != calc::InlandWater::NONE || swamp || sample.temperature < 2.0f) continue;
            ++land;
            const glm::vec3 at = {xz.x, height, xz.y};
            wet += calc::water_underfoot(at, 0.0f, 1.0f, SEED) > 0.35f ? 1 : 0;
            dry += calc::water_underfoot(at, 0.0f, 0.0f, SEED) > 0.0f ? 0 : 1;
        }
        std::printf("       after rain %.1f %% of %u places on land stand in puddles\n", 100.0 * wet / land, land);
        check(wet > 0 && wet < land / 3, "puddles stand here and there after rain");
        check(dry == land, "without rain there are none");

        // where a stream is deeper than the soles
        uint32_t deep = 0, splashes = 0;
        for (int32_t k = 0; k < 9; ++k) {
            for (const calc::ChannelSegment &segment: calc::water_tile(glm::ivec2(k % 3, k / 3) - 1, SEED).segments) {
                glm::vec2 at = 0.5f * (segment.from + segment.to);
                for (uint32_t i = 0; i < 6; ++i) at = 0.5f * (segment.from + segment.to) - calc::channel_warp(at, SEED);
                const calc::InlandWater water = calc::terrain_column(at, SEED).water;
                const float height = calc::surface_height(at.x, at.y, SEED);
                if (deep >= 300 || water.weight <= 0.0f || height > water.level - 0.1f || height < water.level - 1.5f || height < 1.0f) continue;
                if (climate::sample(at, height, 1.0f, SEED).temperature < -4.0f) continue;
                ++deep;
                splashes += calc::water_underfoot({at.x, height, at.y}, 0.0f, 0.0f, SEED) > 0.35f ? 1 : 0;
            }
        }
        check(deep > 20 && splashes == deep, "feet splash in shallow rivers");
    }

    /** The map of the caves shows places where one can stand: air over rock, near the asked level. */
    void testPassages() {
        constexpr uint32_t SEED = 1337;
        uint32_t open = 0, sound = 0, outside = 0, wrong = 0;
        for (uint32_t i = 0; i < 1500; ++i) {
            const glm::vec2 xz = {25000.0f + 13.0f * static_cast<float>(i % 50), -27000.0f + 17.0f * static_cast<float>(i / 50)};
            const calc::TerrainColumn column = calc::terrain_column(xz, SEED);
            const float level = column.height - 90.0f;
            const Passage passage = calc::passage_at(column, level, SEED);
            if (passage.kind == Passage::Kind::OPEN) {
                ++open;
                const bool air = calc::terrain_density(column, passage.ground + 0.3f, SEED) < 0.0f;
                const bool rock = calc::terrain_density(column, passage.ground - 0.3f, SEED) > 0.0f;

                // the ground is not found below the deepest halls
                sound += (air && rock) || passage.ground < level - 95.0f ? 1 : 0;
                wrong += passage.away > 25.0f || passage.ground > level + 25.0f ? 1 : 0;
            }
            outside += calc::passage_at(column, column.height + 60.0f, SEED).kind == Passage::Kind::OUTSIDE ? 1 : 0;
        }
        std::printf("       %.1f %% of 1500 lines meet a passage, %u of %u with a ground to stand on\n", 100.0 * open / 1500, sound, open);
        check(open > 100 && sound == open && wrong == 0, "the map of the caves shows places to stand on");
        check(outside == 1500, "above the ground it shows no caves");
    }

    /** Walking starts and stops softly, equally at every frame rate, and the head comes to rest again. */
    void testWalkMotion() {
        const auto speedAfter = [](const Gait &gait, const double seconds, const float frame) {
            WalkMotion motion;
            const double full = WALK_SPEED * gait.pace;
            double way = 0, last = 0;
            for (int32_t i = 0; i < std::lround(seconds / frame); ++i) {
                last = motion.slide({full, 0.0}, gait.starting, false, frame).x;
                way += last;
            }
            double slid = 0;
            for (int32_t i = 0; i < std::lround(3.0 / frame); ++i) slid += motion.slide({0.0, 0.0}, gait.starting, false, frame).x;
            return glm::dvec3(last / frame / full, way, slid);
        };
        bool reached = true, alike = true;
        for (const Gait &gait: {STROLL, WALK, RUN}) {
            const glm::dvec3 half = speedAfter(gait, 0.5 * gait.starting, 0.001f), done = speedAfter(gait, 1.02 * gait.starting, 0.001f);
            const glm::dvec3 slow = speedAfter(gait, 1.5, 1.0f / 30.0f), fast = speedAfter(gait, 1.5, 1.0f / 240.0f);
            reached = reached && half.x > 0.45 && half.x < 0.55 && done.x > 0.999;
            alike = alike && std::abs(slow.y - fast.y) < 0.05 && std::abs(slow.z - fast.z) < 0.05;
            std::printf("       %.1f m/s after %.1f s, slides %.1f m\n", WALK_SPEED * gait.pace, gait.starting, fast.z);
        }
        check(reached, "the full speed is reached after 0.2, 0.6 and 1 s");
        check(alike, "the way does not depend on the frame rate");

        WalkMotion motion;
        double highest = 0, rest = 0;
        for (uint32_t i = 0; i < 600; ++i) {
            const bool walking = i < 300;
            const WalkMotion::Sway sway = motion.sway(2.0 * i / 60.0, walking ? WALK_SPEED : 0.0f, true, 1.0f, 0.7f, 1.0f / 60.0f);
            highest = std::max(highest, glm::length(sway.offset));
            rest = glm::length(sway.offset) + std::abs(sway.yaw) + std::abs(sway.pitch);
        }
        check(highest > 0.02 && highest < 0.12 && rest < 1e-4, "the head sways while walking and rests while standing");
    }

    void testLightning() {
        constexpr uint32_t SEED = 1337;
        const glm::dvec3 camera = {1000.0, 100.0, -4000.0};
        Lightning storm, shower;
        uint32_t strikes = 0;
        bool placed = true, bounded = true;
        double last = -1.0;
        for (uint32_t step = 0; step < 60000; ++step) {
            const double time = 0.02 * step;
            storm.update(0.02f, time, SEED, [](glm::vec2) { return 1.0f; }, camera);
            shower.update(0.02f, time, SEED, [](glm::vec2) { return 0.5f; }, camera);
            const auto &strike = storm.getStrike();
            if (strike && strike->start != last) {
                last = strike->start;
                ++strikes;
                const double away = glm::distance(glm::dvec2(camera.x, camera.z), glm::dvec2(strike->foot.x, strike->foot.z));
                placed = placed && away > Lightning::NEAREST - 1.0 && away < Lightning::FARTHEST + 1.0 && strike->foot.y >= 0.0;
            }
            const float light = storm.brightness(time);
            bounded = bounded && light >= 0.0f && light <= 1.0f && storm.ambient(time, camera) <= light && storm.ambient(time, {camera.x, 13000.0, camera.z}) == 0.0f;
        }
        std::printf("       %u strikes in 20 minutes of storm\n", strikes);
        check(strikes > 80 && strikes < 300, "a storm strikes every few seconds");
        check(!shower.getStrike(), "no lightning in a mere shower");
        check(placed, "strikes stay within their distance and above the sea");
        check(bounded, "a flash lies between 0 and 1 and does not reach the sky above the clouds");
        check(storm.belowClouds(100.0) == 1.0f && storm.belowClouds(13000.0) == 0.0f, "thunder is heard below the clouds only");
        check(storm.belowClouds(4700.0) > 0.7f && shower.belowClouds(4700.0) == 0.0f, "a mountain in a thundercloud lies below most of it, in a shower above the clouds");

        // among the peaks: the ground there reaches into the clouds and above them
        const auto peak = findHighestPeak(SEED, {0.0f, 0.0f}, 1.7f);
        Lightning high;
        bool low = peak.has_value();
        uint32_t bolts = 0;
        for (uint32_t step = 0; step < 20000 && peak; ++step) {
            high.update(0.05f, 0.05 * step, SEED, [](glm::vec2) { return 1.0f; }, peak->eye);
            const auto &strike = high.getStrike();
            if (!strike || strike->start != 0.05 * step) continue;
            low = low && strike->foot.y <= strike->clouds;
            ++bolts;
        }
        std::printf("       %u strikes around a peak of %.0f m\n", bolts, peak ? peak->eye.y : 0.0);
        check(low, "no lightning strikes a summit within or above the clouds");
    }

    void testSmoke() {
        constexpr uint32_t SEED = 1337;
        uint32_t smoke = 0, steam = 0;
        bool molten = true, same = true;

        // the last two: volcanoes whose lava runs into the sea
        std::vector<uint32_t> steamAt;
        for (const glm::vec2 place: {glm::vec2(360688.0f, 579828.0f), glm::vec2(866871.0f, -107388.0f), glm::vec2(1101881.0f, 294247.0f)}) {
            const std::vector<SmokePlume> plumes = smokePlumesNear(SEED, place, 16000.0f, 20);
            const uint32_t before = steam;
            const std::vector<SmokePlume> again = smokePlumesNear(SEED, place + glm::vec2(900.0f, -700.0f), 20000.0f, 40);
            for (const SmokePlume &plume: plumes) {
                const glm::vec2 xz = {plume.vent.x, plume.vent.z};
                const bool crater = plume.glow.x > 0.0f;
                (crater ? smoke : steam)++;
                const calc::TerrainColumn column = calc::terrain_column(xz, SEED);
                molten = molten && column.water.kind == calc::InlandWater::LAVA && std::abs(column.height - plume.vent.y) < 8.0f;
                same = same && std::ranges::any_of(again, [&](const SmokePlume &other) { return other.vent == plume.vent && other.nature == plume.nature; });
            }
            steamAt.push_back(steam - before);
        }
        std::printf("       %u plumes of smoke, %u of steam\n", smoke, steam);
        check(smoke >= 4 && steamAt[1] > 0 && steamAt[2] > 0, "craters with lava smoke, lava in the sea steams");
        check(molten, "every plume rises from lava");
        check(same, "a plume does not depend on where the search starts");

        // over hot springs: out of the water of a lake
        const auto spring = findBiomeSpot(SEED, {0.0f, 0.0f}, Biome::HOT_SPRINGS, 1.7f);
        const std::vector<SmokePlume> steams = spring ? springPlumesNear(SEED, {spring->eye.x, spring->eye.z}, 2000.0f, 4) : std::vector<SmokePlume>();
        check(!steams.empty() && std::ranges::all_of(steams, [](const SmokePlume &plume) {
            const calc::InlandWater water = calc::inland_water({plume.vent.x, plume.vent.z}, SEED);
            return water.kind == calc::InlandWater::LAKE && std::abs(water.level - plume.vent.y) < 0.1f;
        }), "steam rises from the lakes over hot springs");
    }

    /** Beaches and reefs end in shallow water, all of the deep sea is ocean. */
    void testSeas() {
        constexpr uint32_t SEED = 1337;
        uint32_t deep = 0, wrong = 0, reefs = 0;
        for (int32_t i = 0; i < 160 * 160; ++i) {
            const glm::vec2 xz = {static_cast<float>(i % 160 - 80) * 9011.0f, static_cast<float>(i / 160 - 80) * 9011.0f};
            float mountain;
            const float height = calc::base_height_dry(xz, SEED, &mountain);
            const BiomeSample there = climate::sample(xz, height, 1.0f, SEED);
            deep += height < -climate::DEEP_WATER;
            wrong += height < -climate::DEEP_WATER && (there.primary != Biome::OCEAN || there.blend > 0.0f);
            reefs += height < -1.0f && there.primary == Biome::CORAL_COAST;
        }
        std::printf("       %u places in the deep sea, %u of them a coast; %u reefs\n", deep, wrong, reefs);
        check(deep > 1000 && wrong == 0, "the deep sea is no coast");
        check(reefs > 5, "there are reefs in shallow water");
    }

    /** Every step of the rivers in the net has falling water: none is cut away by the valley of another river. */
    void testLips() {
        uint32_t lips = 0, swallowed = 0, missing = 0;

        // the first one: rivers beside deep valleys
        const std::array<std::pair<uint32_t, glm::vec2>, 5> places = {
                {{1337u, {162490.0f, -276930.0f}}, {1337u, {-57000.0f, -69000.0f}}, {3806370u, {-107000.0f, -68000.0f}}, {1u, {0.0f, 0.0f}}, {7u, {0.0f, 0.0f}}}};
        for (const auto &[seed, place]: places) {
            constexpr float RADIUS = 6000.0f;
            const std::vector<Waterfall> falls = waterfallsNear(seed, place, RADIUS + 100.0f);
            const calc::WaterTile &tile = calc::water_tile(glm::ivec2(glm::floor(place / calc::WATER_TILE)), seed);

            // in the bed of a lower river, that runs beside its tributary before they join: no step there
            const auto inLower = [&](const calc::ChannelLip &lip) {
                return std::ranges::any_of(tile.segments, [&](const calc::ChannelSegment &segment) {
                    const calc::ChannelPoint at = calc::nearest_on(segment, lip.xz);
                    return at.t < 2.0f * at.halfWidth + 4.0f && at.level < lip.lower - 0.5f && at.upper < lip.upper - 1.0f;
                });
            };
            for (const calc::ChannelLip &lip: tile.lips) {

                // no springs: they have hardly any water; and nothing in the sea
                const bool counts = glm::distance(lip.xz, place) < RADIUS && lip.upper - lip.lower >= 4.5f && lip.halfWidth > 1.5f && lip.lower > 2.0f;
                if (!counts) continue;
                const bool falling = std::ranges::any_of(falls, [&](const Waterfall &fall) {
                    const float shared = std::min(fall.upper, lip.upper) - std::max(fall.lower, lip.lower);
                    return glm::distance(fall.lip, lip.xz) < 70.0f && shared > 0.5f * (lip.upper - lip.lower);
                });
                ++lips;
                const bool lost = !falling && inLower(lip);
                swallowed += lost;
                missing += !falling && !lost;
            }
        }
        std::printf("       %u steps of rivers, %u without falling water, %u in the bed of a lower river\n", lips, missing, swallowed);
        check(lips > 200 && missing * 100 < lips && swallowed * 50 < lips, "falling water at the steps of the rivers");
    }

    /** The valleys of the teleport menu: on dry ground beside a stream, between two slopes, never in a desert. */
    void testValleys() {
        bool found = true, standing = true, deep = true, humid = true;
        for (const uint32_t seed: {1337u, 3806370u, 1u, 7u}) {
            for (const glm::vec2 near: {glm::vec2(0.0f), glm::vec2(162578.0f, -276936.0f), glm::vec2(-462433.0f, -163944.0f)}) {
                const auto spot = findValley(seed, near, 1.7f);
                if (!spot) std::printf("       seed %u: none around (%.0f, %.0f)\n", seed, near.x, near.y);
                found = found && spot;
                if (!spot) continue;
                const glm::vec2 eye = {spot->eye.x, spot->eye.z}, way = glm::normalize(glm::vec2(spot->lookAt.x, spot->lookAt.z) - eye);
                const float ground = calc::surface_height(eye.x, eye.y, seed);
                standing = standing && std::abs(static_cast<float>(spot->eye.y) - ground - 1.7f) < 0.05f;

                // both sides of the view
                const auto rise = [&](const float side) {
                    float highest = -1e9f, mountain;
                    for (float d = 60.0f; d <= 400.0f; d += 20.0f) {
                        highest = std::max(highest, calc::base_height_dry(eye + glm::vec2(-way.y, way.x) * side * d, seed, &mountain));
                    }
                    return highest - ground;
                };
                const float lower = std::min(rise(1.0f), rise(-1.0f));
                deep = deep && lower > 0.5f * VALLEY_DEPTH;
                const BiomeSample sample = climate::sample(eye, ground, 1.0f, seed);
                humid = humid && sample.humidity > 0.3f && sample.primary != Biome::DESERT && sample.primary != Biome::DUNES;
                std::printf("       seed %u: %s at (%.0f, %.0f), slopes of %.0f m and more\n", seed, BIOME_NAMES[static_cast<size_t>(sample.primary)], eye.x,
                            eye.y, lower);
            }
        }
        check(found, "there is a valley everywhere");
        check(standing, "valleys are looked at from their ground");
        check(deep, "valleys have a slope on both sides");
        check(humid, "valleys lie outside of the deserts");
    }

    /** The entrances of the teleport menu: a way of 150 m into the rock, below a wall that leans out in many places. */
    void testCliffs() {
        bool found = true, open = true;
        uint32_t steep = 0, leaning = 0;
        for (const uint32_t seed: {1337u, 3806370u, 1u, 7u}) {
            const auto spot = findCaveMouth(seed, {0.0f, 0.0f}, 1.7f);
            found = found && spot;
            if (!spot) continue;
            const glm::vec2 entrance = {spot->lookAt.x, spot->lookAt.z};
            const glm::vec2 inward = glm::normalize(entrance - glm::vec2(spot->eye.x, spot->eye.z));
            const glm::vec2 side = {-inward.y, inward.x};
            for (float along = 0.0f; along <= calc::MOUTH_LENGTH; along += 5.0f) {
                float best = 1e9f;
                for (float across = -26.0f; across <= 26.0f; across += 2.0f) {
                    const calc::TerrainColumn column = calc::terrain_column(entrance + inward * along + side * across, seed);
                    const float down = std::max(along - 12.0f, 0.0f) / (calc::MOUTH_LENGTH - 12.0f);
                    best = std::min(best, calc::hollow_density(column, column.cliff.low - calc::MOUTH_DROP * down + 3.0f, seed));
                }
                open = open && best < -0.5f;
            }

            // rock above air, higher than the foot
            for (float across = -200.0f; across <= 200.0f; across += 5.0f) {
                for (float along = -20.0f; along <= 20.0f; along += 2.0f) {
                    const calc::TerrainColumn column = calc::terrain_column(entrance + inward * along + side * across, seed);
                    for (float y = column.cliff.low + 6.0f; y < column.cliff.low + column.cliff.rise - 6.0f; y += 2.0f) {
                        const bool above = calc::rock_density(column, y + 2.0f, seed) > 0.0f, here = calc::rock_density(column, y, seed) > 0.0f;
                        steep += above != here;
                        leaning += above && !here;
                    }
                }
            }
        }
        std::printf("       %u of %u crossings of the walls lean out\n", leaning, steep);
        check(found, "every seed has a cave entrance");
        check(open, "the way into the caves is open");
        check(leaning > 100, "cliffs lean out beyond 90 degrees");
    }

    /** The rock walls of the teleport menu: a kilometre high in places, faces of 60 degrees and more, long and never round. */
    void testRockWalls() {
        bool found = true, tall = true, rock = true;
        for (const uint32_t seed: {1337u, 3806370u, 1u, 7u}) {
            const auto spot = findRockWall(seed, {0.0f, 0.0f}, 1.7f);
            found = found && spot;
            if (!spot) continue;
            const glm::vec2 middle = {spot->lookAt.x, spot->lookAt.z};
            const glm::vec2 inward = glm::normalize(middle - glm::vec2(spot->eye.x, spot->eye.z)), side = {-inward.y, inward.x};
            const float foot = calc::terrain_column(middle - inward * 300.0f, seed).height;
            const float top = calc::terrain_column(middle + inward * 300.0f, seed).height;
            tall = tall && top - foot > 650.0f;

            // the surface in the steps of the wall: area of the faces by their slope
            uint32_t steep = 0, leaning = 0, faces = 0;
            constexpr float E = 2.0f;
            for (float across = -300.0f; across <= 300.0f; across += 30.0f) {
                for (float y = foot + 0.25f * (top - foot); y < top - 0.1f * (top - foot); y += 9.0f) {
                    const auto density = [&](const float along, const float up) {
                        return calc::rock_density(calc::terrain_column(middle + side * across + inward * along, seed), y + up, seed);
                    };
                    float before = density(-300.0f, 0.0f);
                    for (float along = -300.0f + E; along <= 400.0f && before <= 0.0f; along += E) {
                        const float here = density(along, 0.0f);
                        if (here > 0.0f && calc::terrain_column(middle + side * across + inward * along, seed).cliff.rise > 100.0f) {
                            // rise of the density into the rock and upwards
                            const float in = density(along + E, 0.0f) - density(along - E, 0.0f), up = density(along, E) - density(along, -E);
                            ++faces;
                            steep += std::abs(up) < 0.5774f * in;
                            leaning += up > 0.0f;
                        }
                        before = here;
                    }
                }
            }
            std::printf("       seed %u: %.0f m, %u of %u places on the face at 60 degrees or more, %u lean out\n", seed, top - foot, steep, faces, leaning);
            rock = rock && steep > 0.8f * static_cast<float>(faces) && leaning > faces / 20;
        }
        check(found, "every seed has a rock wall");
        check(tall, "rock walls are high");
        check(rock, "the faces of rock walls are steeper than 60 degrees");

        // the lines of the walls cannot close: they are crossed in one direction only
        bool open = true;
        for (const uint32_t seed: {1337u, 3806370u, 1u, 7u}) {
            for (uint32_t i = 0; i < 40; ++i) {
                const float a = 0.7853982f * static_cast<float>(i % 8);
                const glm::vec2 ahead = {std::cos(a), std::sin(a)};
                const glm::vec2 from = glm::vec2(-ahead.y, ahead.x) * (static_cast<float>(i) - 20.0f) * 9000.0f;
                for (float t = -200000.0f; t < 200000.0f; t += 10000.0f) {
                    open = open && calc::wall_course(from + ahead * (t + 30000.0f), ahead, seed) > calc::wall_course(from + ahead * t, ahead, seed);
                }
            }
        }
        check(open, "no rock wall runs around a tower");

        // points on the faces of the walls, by the eighth of the compass they look to
        std::array<uint32_t, 8> facing = {};
        for (int32_t i = 0; i < 300 * 300; ++i) {
            const glm::vec2 xz = glm::vec2(i % 300 - 150, i / 300 - 150) * 1500.0f;
            const calc::DryLand land = calc::dry_land(xz, calc::continent(xz, 1337), 1337);
            if (land.wall.wall < 100.0f || std::abs(land.wall.line.distance) > 1500.0f) continue;
            const glm::vec2 inward = land.wall.line.inward;
            ++facing[static_cast<int32_t>(std::floor(std::atan2(inward.y, inward.x) / 0.7853982f)) & 7];
        }
        const auto [fewest, most] = std::ranges::minmax(facing);
        std::printf("       faces of the walls by direction: %u to %u in every eighth\n", fewest, most);
        check(fewest > 0 && most < 6 * fewest, "the rock walls face all directions");
    }

    /** Count and mean height: change only when the placement itself changes (update the numbers then). */
    template<typename T>
    void checkPlacement(const std::vector<T> &placed, const size_t count, const double meanY, const char *what) {
        double sum = 0;
        for (const T &p: placed) sum += p.position.y;
        const double mean = placed.empty() ? 0 : sum / static_cast<double>(placed.size());
        const bool ok = placed.size() == count && std::abs(mean - meanY) < 0.01;
        check(ok, what);
        if (!ok) std::printf("       count %zu (expected %zu), mean y %.3f (expected %.3f)\n", placed.size(), count, mean, meanY);
    }

    /** Whoever falls into a pit lands on rock, however deep it is. */
    void testPits() {
        uint32_t pits = 0, deep = 0, hanging = 0;
        for (int32_t i = 0; i < 90000; ++i) {
            const glm::vec2 xz = (glm::vec2(-1600 + i % 300, -700 + i / 300) + 0.5f) * calc::KARST_CELL;
            calc::Doline dl;
            if (!calc::doline_at(xz, 1337, dl) || dl.pitDepth <= 100.0f) continue;
            const calc::TerrainColumn column = calc::terrain_column(dl.centre, 1337);
            const float ground = calc::surface_height(column, 1337), down = column.height - ground;
            if (down > 40.0f && column.cliff.rise <= 0.0f) {
                ++pits;
                deep += down > calc::SURFACE_SEARCH + 5.0f;
                hanging += !calc::is_solid(column, ground - 0.1f, 1337);
            }
        }
        std::printf("       %u open pits, %u of them deeper than 85 m, %u with a floor of air\n", pits, deep, hanging);
        check(deep > 10 && hanging == 0, "the floor of a pit is rock");
    }

    /** The water of a swamp stays on level ground: none climbs the sides of a valley that a river has cut into the hills of the zone. */
    void testSwamps() {
        constexpr uint32_t SEED = 1;
        uint32_t slopes = 0, wet = 0, swampy = 0;
        for (int32_t j = -30; j <= 30; ++j) {
            for (int32_t i = -30; i <= 30; ++i) {
                const glm::vec2 xz = glm::vec2(-54250.0f, -16174.0f) + 10.0f * glm::vec2(i, j);
                float mountain;
                const float height = calc::base_height(xz, SEED, &mountain);
                const float x = calc::base_height(xz + glm::vec2(4.0f, 0.0f), SEED, &mountain) - height;
                const float z = calc::base_height(xz + glm::vec2(0.0f, 4.0f), SEED, &mountain) - height;
                const float slope = std::hypot(x, z) / 4.0f;
                if (height < 8.0f || height > 20.0f || slope < 0.55f) continue;
                ++slopes;
                wet += calc::swamp_level(height, calc::swamp_standing_at(xz, height, SEED)) > height - 2.0f ? 1 : 0;
                swampy += climate::sample(xz, height, 1.0f / std::sqrt(1.0f + slope * slope), SEED).primary == Biome::SWAMP ? 1 : 0;
            }
        }
        std::printf("       %u places on the slopes of a valley, %u with standing water, %u swamps\n", slopes, wet, swampy);
        check(slopes > 50 && wet == 0 && swampy == 0, "no swamp climbs a slope");
        check(calc::swamp_level(5.0f, calc::swamp_standing(0.01f)) > 5.0f, "the water of a level swamp stands above the ground");
    }

    void testPlacement() {
        checkPlacement(placePlants(1337, {-837, -381}, false), 43, 24.556, "trees of a swamp cell at a border");
        checkPlacement(placePlants(1337, {-131, -532}, true), 47, 121.592, "shrubs of a peat cell");
        const auto stones = placeCaveObjects(1337, {104, -3, -10});
        checkPlacement(stones, 628, -159.966, "dripstones of a limestone cell");
        bool rooted = true;
        for (const CaveObject &d: stones) {
            rooted = rooted && drawnDensity(glm::vec3(d.position), 1337) > -LOOSE;
        }
        check(rooted, "dripstone roots lie in the rock");
    }

    /** The impostors in the distance must be of the same species as the trees near the camera, in the same shares. */
    void testFarTrees() {
        constexpr uint32_t SEED = 1337;
        constexpr int32_t AROUND = 6;
        const FarTrees far = FarTrees::create();
        const auto count = defaultSpecies().size();
        for (const glm::vec2 centre: {glm::vec2(132214, 64475), glm::vec2(2265, 4200)}) {
            std::vector<float> placed(FarTrees::SPECIES), drawn(FarTrees::SPECIES);
            float trees = 0, lots = 0;
            for (int32_t i = 0; i < (2 * AROUND + 1) * (2 * AROUND + 1); ++i) {
                const glm::ivec2 cell = glm::ivec2(glm::floor(centre / static_cast<float>(PLANT_CELL))) +
                                        glm::ivec2(i % (2 * AROUND + 1), i / (2 * AROUND + 1)) - AROUND;
                for (const Plant &plant: placePlants(SEED, cell, false)) {
                    ++placed[plant.species];
                    ++trees;
                }
                const glm::vec2 at = (glm::vec2(cell) + 0.5f) * static_cast<float>(PLANT_CELL);
                const calc::TerrainColumn column = calc::terrain_column(at, SEED);
                const BiomeSample s = climate::sample(climate::climate_column(at, SEED), column.height, 0.98f, column.water);
                const auto nearest = [](const float x, const uint32_t size) {
                    return static_cast<uint32_t>(std::clamp(static_cast<int64_t>(std::lround(x)), int64_t{0}, static_cast<int64_t>(size) - 1));
                };
                const uint32_t t = nearest((s.temperature - FarTrees::COLDEST) / FarTrees::TEMPERATURE_STEP, FarTrees::TEMPERATURES);
                const uint32_t h = nearest(s.humidity * (FarTrees::HUMIDITIES - 1), FarTrees::HUMIDITIES);
                for (uint32_t lot = 0; lot < FarTrees::LOTS; ++lot) {
                    drawn[far.speciesOf(s.primary, t, h, lot)] += 1.0f - s.blend;
                    drawn[far.speciesOf(s.secondary, t, h, lot)] += s.blend;
                    ++lots;
                }
            }
            float largest = 0;
            for (size_t i = 0; i < count; ++i) largest = std::max(largest, std::abs(placed[i] / trees - drawn[i] / lots));
            std::printf("     shares of the species near and far differ by up to %.3f of %.0f trees\n", largest, trees);
            check(largest < 0.08f, "far trees are of the species that grow there");
        }
    }

    /** What has to stay while chunks are still to come: whatever shares their place, finer or coarser. */
    void testMissingChunks() {
        MissingChunks missing(5);
        missing.add({{-3, 2, 5}, 0, ChunkKey::NO_HOLE});
        missing.add({{4, 0, -1}, 2, 7u});
        check(missing.overlap({{-3, 2, 5}, 0, ChunkKey::NO_HOLE}) && missing.overlap({{-2, 1, 2}, 1, 9u}) && missing.overlap({{-1, 0, 0}, 4, ChunkKey::NO_HOLE}),
              "a missing chunk keeps the coarser ones around it");
        check(missing.overlap({{19, 3, -4}, 0, ChunkKey::NO_HOLE}) && missing.overlap({{9, 1, -1}, 1, ChunkKey::NO_HOLE}) && missing.overlap({{4, 0, -1}, 2, 12u}),
              "and the finer ones in its place");
        check(!missing.overlap({{-2, 2, 5}, 0, ChunkKey::NO_HOLE}) && !missing.overlap({{20, 0, -1}, 0, ChunkKey::NO_HOLE}) && !missing.overlap({{5, 0, -1}, 2, 7u}) &&
              !missing.overlap({{-1, 1, 2}, 1, ChunkKey::NO_HOLE}), "but not their neighbours");
    }

    /** far_trees.vert takes the biome from the slope of the ground: as many trees as near the camera, also high on a flat mountain. */
    void testFarDensity() {
        constexpr uint32_t SEED = 1337;
        constexpr int32_t AROUND = 5;
        constexpr float SPAN = 8.0f, STEEPEST = 0.75f;
        for (const glm::vec2 centre: {glm::vec2(-10439, -84190), glm::vec2(0, 6000), glm::vec2(96000, -111000)}) {
            float placed = 0, expected = 0;
            for (int32_t i = 0; i < (2 * AROUND + 1) * (2 * AROUND + 1); ++i) {
                const glm::ivec2 cell = glm::ivec2(glm::floor(centre / static_cast<float>(PLANT_CELL))) +
                                        glm::ivec2(i % (2 * AROUND + 1), i / (2 * AROUND + 1)) - AROUND;
                placed += static_cast<float>(placePlants(SEED, cell, false).size());
                const glm::vec2 at = (glm::vec2(cell) + 0.5f) * static_cast<float>(PLANT_CELL);
                const auto rise = [&at](const glm::vec2 way) {
                    return (calc::terrain_column(at + way, SEED).height - calc::terrain_column(at - way, SEED).height) / (2.0f * SPAN);
                };
                const float steep = glm::length(glm::vec2(rise({SPAN, 0}), rise({0, SPAN})));
                const calc::TerrainColumn column = calc::terrain_column(at, SEED);
                const BiomeSample s = climate::sample(climate::climate_column(at, SEED), column.height, 1.0f / std::sqrt(1.0f + steep * steep), column.water);
                const float density = glm::mix(BIOME_VEGETATION[static_cast<size_t>(s.primary)].trees, BIOME_VEGETATION[static_cast<size_t>(s.secondary)].trees, s.blend);
                expected += steep > STEEPEST ? 0.0f : density * static_cast<float>(PLANT_CELL * PLANT_CELL);
            }
            std::printf("     %.0f trees near the camera, %.0f in the distance\n", placed, expected);
            check(std::abs(placed - expected) < 0.15f * placed, "as many trees in the distance as near the camera");
        }
    }

    /** Every stone of the ruins stands in the ground, lies on it, or rests on the standing ones; no tree among them. */
    void testRuins() {
        uint32_t sites = 0;
        size_t stones = 0;
        bool grounded = true, clear = true;
        for (int32_t x = -12; x < 12; ++x) {
            for (int32_t z = -12; z < 12; ++z) {
                const auto site = ruinSite(1337, {x, z});
                if (!site) continue;
                ++sites;
                const glm::ivec2 from = glm::floor((site->centre - double(site->radius)) / PLANT_CELL);
                const glm::ivec2 to = glm::floor((site->centre + double(site->radius)) / PLANT_CELL);
                for (int32_t cz = from.y; cz <= to.y; ++cz) {
                    for (int32_t cx = from.x; cx <= to.x; ++cx) {
                        for (const Plant &p: placeRuins(1337, {cx, cz})) {
                            const bool lintel = defaultSpecies()[p.species].name == "덮개돌";
                            const float ground = calc::surface_height(float(p.position.x), float(p.position.z), 1337);
                            grounded = grounded && (lintel ? p.position.y > ground + 2.2 : p.position.y < ground);
                            ++stones;
                        }
                        for (const Plant &p: placePlants(1337, {cx, cz}, false)) {
                            clear = clear && glm::distance(glm::dvec2(p.position.x, p.position.z), site->centre) >= site->radius;
                        }
                    }
                }
            }
        }
        std::printf("       %u sites in 576 grid cells, %zu stones\n", sites, stones);
        check(sites > 0 && stones > 0, "there are ruins");
        check(grounded, "the stones of the ruins touch the ground or lie on the others");
        check(clear, "no trees in the ruins");

        // close above the sea, where the noise lifts the ground into the snow
        uint32_t snowy = 0;
        for (const Plant &p: placeRuins(1337, glm::ivec2(glm::floor(glm::dvec2(97408.5, -82476.4) / PLANT_CELL)))) snowy += p.snow > 100 ? 1 : 0;
        check(snowy > 0, "a ruin on snow carries snow");
    }
} // namespace

/** Without arguments all tests, otherwise only those of one part: number of the part (from 0), number of parts. */
namespace {
    /** Loudest sample and mean strength of some seconds of sound. */
    struct Loudness {
        float peak = 0;
        float mean = 0;
        bool finite = true;
    };

    Loudness listen(audio::SoundScape &scape, const float seconds) {
        std::vector<float> samples(2 * static_cast<size_t>(seconds * audio::SAMPLE_RATE));
        scape.render(samples);
        Loudness result;
        double sum = 0;
        for (const float x: samples) {
            result.finite = result.finite && std::isfinite(x);
            result.peak = std::max(result.peak, std::abs(x));
            sum += static_cast<double>(x) * x;
        }
        result.mean = static_cast<float>(std::sqrt(sum / static_cast<double>(samples.size())));
        return result;
    }

    /** A sound stays where it is in the world while the listener turns and walks, but the own feet stay below the head. */
    void testDirections() {
        using audio::SoundKey;
        audio::SoundScape scape;

        // of 0.6 s: how much louder the right ear is than the left one, -1 .. 1
        const auto lean = [&scape](const float turned, const glm::dvec2 at) {
            scape.set({.at = at, .right = {std::cos(turned), std::sin(turned)}, .volume = 1});
            std::vector<float> samples(2 * 4800);
            scape.render(samples);
            std::array<double, 2> energy = {};
            for (uint32_t k = 0; k < 6; ++k) {
                scape.render(samples);
                for (size_t i = 0; i < samples.size(); ++i) energy[i % 2] += static_cast<double>(samples[i]) * samples[i];
            }
            return static_cast<float>((energy[1] - energy[0]) / (energy[0] + energy[1]));
        };
        constexpr float HALF = 3.14159265f;
        scape.play({.key = SoundKey::WOLF, .distance = 100, .at = {100, 0}, .aside = 1, .dice = 5});
        const float right = lean(0, {0, 0}), ahead = lean(0.5f * HALF, {0, 0}), left = lean(HALF, {0, 0}), passed = lean(0, {200, 0});
        std::printf("       a wolf at the right %.2f, ahead %.2f, at the left after turning %.2f, after walking past it %.2f\n", right, ahead, left, passed);
        check(right > 0.5f && std::abs(ahead) < 0.25f && left < -0.5f && passed < -0.5f, "sounds keep their place while the head turns");

        audio::SoundScape feet;
        const auto stepLean = [&feet](const glm::vec2 ear) {
            feet.set({.right = ear, .volume = 1});
            std::vector<float> samples(2 * 24000);
            feet.render(samples);
            feet.play({.key = SoundKey::STEP, .pan = 0.6f, .dice = 5});
            feet.render(samples);
            std::array<double, 2> energy = {};
            for (size_t i = 0; i < samples.size(); ++i) energy[i % 2] += static_cast<double>(samples[i]) * samples[i];
            return energy[1] > 1.5 * energy[0];
        };
        check(stepLean({1, 0}) && stepLean({-1, 0}), "the own steps turn with the head");
    }

    /** Every sound is audible, none leaves the range, and with the volume at 0 nothing is left. */
    void testSounds() {
        using audio::SoundKey;
        bool finite = true, audible = true;
        const auto hear = [&](const char *name, const audio::SoundState &state, const float seconds) {
            audio::SoundScape scape;
            scape.set(state);
            listen(scape, 2.0f);
            const Loudness loudness = listen(scape, seconds);
            finite = finite && loudness.finite;
            if (loudness.mean < 0.002f || loudness.peak > 0.9f) {
                audible = false;
                std::printf("       %s: mean %.4f, peak %.3f\n", name, loudness.mean, loudness.peak);
            }
            return loudness.mean;
        };
        const float breeze = hear("breeze", {.volume = 1, .wind = 0.2f}, 4), gale = hear("gale", {.volume = 1, .wind = 1}, 4);
        hear("rain", {.volume = 1, .rain = 1}, 4);
        hear("surf", {.volume = 1, .surf = {1, {0.5f, 0}}}, 12);
        hear("river", {.volume = 1, .river = {1}}, 4);
        hear("fall", {.volume = 1, .fall = {1}}, 4);
        hear("cave", {.volume = 1, .cave = 1}, 12);
        hear("sand", {.volume = 1, .wind = 0.7f, .grit = 1}, 4);
        hear("cicadas", {.volume = 1, .cicadas = 1}, 9);
        hear("lava", {.volume = 1, .lava = {1}}, 4);
        hear("water", {.volume = 1, .underwater = 1}, 4);
        hear("crickets", {.volume = 1, .crickets = 1}, 4);
        check(audible && finite, "every surrounding sound is audible and within the range");
        check(gale > 3.0f * breeze, "a gale is much louder than a breeze");

        const auto sound = [&](const audio::SoundEvent &event, const float seconds) {
            audio::SoundScape scape;
            scape.set({.volume = 1});
            listen(scape, 2.0f);
            scape.play(event);
            const Loudness loudness = listen(scape, seconds);
            finite = finite && loudness.finite;
            return loudness;
        };
        bool heard = true;
        for (const Ground ground: {Ground::SNOW, Ground::SAND, Ground::GRASS, Ground::LEAVES, Ground::ROCK, Ground::WATER}) {
            heard = heard && sound({.key = SoundKey::STEP, .strength = 0.6f, .dice = 3, .ground = ground}, 0.6f).peak > 0.02f;
        }
        for (const Ground ground: {Ground::SNOW, Ground::SAND, Ground::GRASS, Ground::ROCK}) {
            heard = heard && sound({.key = SoundKey::HOOF, .distance = 5, .dice = 3, .ground = ground}, 0.6f).peak > 0.02f;
            heard = heard && sound({.key = SoundKey::PAD, .distance = 5, .strength = 1.5f, .dice = 3, .ground = ground, .size = 1.5f}, 0.6f).peak > 0.004f;
        }
        for (uint32_t key = static_cast<uint32_t>(SoundKey::SONG); key < static_cast<uint32_t>(SoundKey::HOOF); ++key) {
            for (uint32_t dice = 1; dice <= 6; ++dice) {
                const Loudness loudness = sound({.key = static_cast<SoundKey>(key), .distance = 20, .dice = dice}, 2);
                if (loudness.peak > 0.02f && loudness.peak < 0.9f) continue;
                heard = false;
                std::printf("       event %u, dice %u: peak %.3f\n", key, dice, loudness.peak);
            }
        }

        // a call is no row of the same notes
        bool alive = true;
        audio::Noise form(77);
        for (uint32_t i = 0; i < 40; ++i) {
            const audio::Throat throat({.least = 3, .most = 8}, {}, form, 1.0f, 10.0f);
            const std::vector<audio::Throat::Note> &notes = throat.getNotes();
            for (size_t k = 1; k < notes.size(); ++k) {
                const float longer = std::abs(std::log2(notes[k].length / notes[k - 1].length)), higher = std::abs(std::log2(notes[k].pitch / notes[k - 1].pitch));
                alive = alive && longer + higher + std::abs(notes[k].level - notes[k - 1].level) > 0.01f && notes[k].start > notes[k - 1].start + notes[k - 1].length;
            }
        }
        check(alive, "no two notes of a call are alike");
        const Loudness near = sound({.key = SoundKey::THUNDER, .distance = 400, .dice = 8}, 9);
        const Loudness far = sound({.key = SoundKey::THUNDER, .distance = 7000, .dice = 8}, 16);
        check(heard && finite, "steps and calls are audible");
        check(near.mean > 4.0f * far.mean && far.peak > 0.02f, "near thunder is much louder than far thunder, which is still audible");

        audio::SoundScape scape;
        scape.set({.volume = 0, .wind = 1, .rain = 1});
        scape.play({.key = SoundKey::THUNDER, .distance = 400});
        check(listen(scape, 2).peak == 0.0f, "at volume 0 there is silence");
    }

    /** Files take the place of the computed sounds; tests/sounds holds tones of 1000 Hz, a broken file and one without a sound. */
    void testRecordings() {
        using audio::SoundKey;
        std::set<std::string> paths;
        for (uint32_t type = 0; type < audio::SOUND_TYPES; ++type) paths.insert(audio::Recordings::pathOf(type));
        check(paths.size() == audio::SOUND_TYPES, "every sound has a file name of its own");
        const auto recordings = std::make_shared<const audio::Recordings>(audio::Recordings::load(BIOME_SIM_TEST_SOUNDS));
        const auto takes = [&](const SoundKey key, const Ground ground = Ground::GRASS) { return recordings->find(key, ground); };
        check(takes(SoundKey::CROW).size() == 2 && takes(SoundKey::WOLF).size() == 1 && takes(SoundKey::GULL).empty() && takes(SoundKey::OWL).empty(),
              "takes are found by their name, a broken file is left out");
        check(takes(SoundKey::STEP, Ground::WATER).size() == 1 && takes(SoundKey::STEP, Ground::WATER).data() != takes(SoundKey::STEP, Ground::SAND).data() &&
                      takes(SoundKey::STEP, Ground::SAND).data() == takes(SoundKey::STEP, Ground::ROCK).data(),
              "a step without a take of its own ground gets the common one");
        check(audio::Recordings::load(std::filesystem::path(BIOME_SIM_TEST_SOUNDS) / "none").find(SoundKey::CROW, Ground::GRASS).empty(), "a missing folder holds no sound");

        // each of them lasts 0.5 s
        bool tones = true;
        for (const SoundKey key: {SoundKey::CROW, SoundKey::CROW, SoundKey::WOLF, SoundKey::STEP}) {
            audio::SoundScape scape;
            scape.setRecordings(recordings);
            scape.set({.volume = 1});
            listen(scape, 2.0f);
            scape.play({.key = key, .at = {10, 0}, .aside = 1, .dice = 5});
            std::vector<float> samples(2 * static_cast<size_t>(0.4f * audio::SAMPLE_RATE));
            scape.render(samples);
            uint32_t rises = 0;
            double left = 0, right = 0;
            for (size_t i = 2; i < samples.size(); i += 2) {
                rises += samples[i - 1] < 0.0f && samples[i + 1] >= 0.0f ? 1 : 0;
                left += static_cast<double>(samples[i]) * samples[i];
                right += static_cast<double>(samples[i + 1]) * samples[i + 1];
            }
            const float pitch = static_cast<float>(rises) / 0.4f, peak = listen(scape, 0.05f).peak;
            listen(scape, 1.0f);
            const float after = listen(scape, 0.2f).peak;
            const bool sounds = pitch > 940.0f && pitch < 1060.0f && right > 1.5 * left && peak > 0.05f && peak < 0.9f && after < 0.02f;
            if (!sounds) std::printf("       sound %u: %.0f Hz, left %.2f, right %.2f, peak %.3f, after %.3f\n", static_cast<uint32_t>(key), pitch, left, right, peak, after);
            tones = tones && sounds;
        }
        check(tones, "recordings keep their pitch, their side and their length");
    }

    /** The land around a point sounds as it should. */
    void testHearing() {
        constexpr uint32_t SEED = 1337;
        const auto fall = nearestWaterfall(SEED, {0.0f, 0.0f}, 80000.0f);
        const float loud = fall ? glm::length(SoundDirector::look(SEED, fall->lip - 25.0f * fall->upstream).fall) : 0.0f;
        const float gone = fall ? glm::length(SoundDirector::look(SEED, fall->lip + 5000.0f * fall->upstream).fall) : 1.0f;

        // from the sea to the land: somewhere between lies the shore
        const glm::vec2 water = {151292.0f, -30633.0f};
        float surf = 0;
        for (uint32_t i = 0; i < 160; ++i) surf = std::max(surf, glm::length(SoundDirector::look(SEED, water + glm::vec2(25.0f * static_cast<float>(i), 0.0f)).surf));
        const auto started = std::chrono::steady_clock::now();
        for (uint32_t i = 0; i < 50; ++i) SoundDirector::look(SEED, water + glm::vec2(0.0f, 40.0f * static_cast<float>(i)));
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count() / 50.0;
        std::printf("       waterfall %.2f, 5 km away %.2f, loudest shore %.2f, %.2f ms per look\n", loud, gone, surf, ms);
        check(loud > 0.3f && gone < loud, "a waterfall is loud beside it");
        check(surf > 0.3f, "the shore has surf");
        check(glm::length(SoundDirector::look(SEED, {360820.0f, 579479.0f}).lava) > 0.3f, "a crater with lava rumbles");
    }

    /** Every language has all the texts, and the same places in them to be filled in. */
    void testTexts() {
        std::istringstream sample("# comment\nfirst = one { $a } two\nsecond =\n    line\n    next\n");
        const auto entries = Localization::parse(sample);
        check(entries.size() == 2 && entries.at("first") == "one { $a } two" && entries.at("second") == "line\nnext", "a text file is read");
        check(Localization::idOf(TextKey::TAB_TIME) == "tab-time", "ids follow the names of the keys");

        // in the order they are read: the words may stand in another order in every language
        const auto places = [](const std::string &text) {
            std::multiset<std::string> found;
            for (size_t at = text.find('{'); at != std::string::npos; at = text.find('{', at + 1)) found.insert(text.substr(at, text.find('}', at) - at));
            return found;
        };
        const std::filesystem::path folder = BIOME_SIM_LOCALES;
        Localization::load(folder / "ko.ftl");
        std::vector<std::multiset<std::string>> expected;
        for (uint32_t i = 0; i < static_cast<uint32_t>(TextKey::COUNT); ++i) expected.push_back(places(Localization::get(static_cast<TextKey>(i))));
        check(Localization::format(TextKey::POSITION_VALUE, {{"z", "2"}, {"x", "{1}"}}) == "x {1} km, z 2 km", "the places of a text are filled in");
        uint32_t wrong = 0;
        for (const auto &file: std::filesystem::directory_iterator(folder)) {
            Localization::load(file.path());
            for (uint32_t i = 0; i < expected.size(); ++i) {
                const auto key = static_cast<TextKey>(i);
                if (places(Localization::get(key)) == expected[i]) continue;
                std::printf("       %s: %s\n", file.path().filename().c_str(), Localization::idOf(key).c_str());
                ++wrong;
            }
        }
        check(wrong == 0, "every language fills in the same places");
    }
} // namespace

#include "ground_tests.hpp"

#include "grass_tests.hpp"

#include "trees_tests.hpp"

#include "flood_tests.hpp"
#include "water_tests.hpp"

#include "life_tests.hpp"

#include "sky_tests.hpp"

#include "shore_tests.hpp"

int main(const int32_t argc, const char *const *argv) {
    constexpr std::array TESTS = {testSurface, testBiomes, testShapes, testBarkHues, testWaterfalls, testLips, testCaveBiomes, testContinent, testRuins, testMissingChunks, testCliffs,
                                  testRockWalls, testValleys, testRivers, testRiverMouths, testHalls, testBorders, testWeather, testPits, testPlacement, testSwamps, testFarTrees, testFarDensity, testSmoke, testSeas, testCrossings, testLightning, testFootsteps, testPuddles, testPassages, testWalkMotion, testWildlife, testFlight, testStature, testMammals, testSounds, testDirections, testRecordings, testHearing, testTexts,

                                  testGroundPieces, testMounds, testRoots, testTrunkFeet, testGroundSpots, testSoilOfDrawnHeight, testPlantsAtCliffs, testDrawnGround,

                                  testTrodden, testRime,

                                  testLeafTwigs, testNearCards, testTreeParts, testBrokenLimbs, testBlossoms, testPoolSize,

                                  testWaterStones, testWaterLevel, testWaterWeed, testRippleWaves,
                                  testFloodOverTime, testFloodField, testFloodedLand, testFloodedHollows, testFloodAlongRivers,

                                  testInsects, testFidgets, testDrinking, testRings, testFleeing, testRisingRiver, testCircling, testObstacles,
                                  testAnimalShades, testGallop, testGrazing, testFeet, testTrails, testTrailLookup, testBurrows, testNests, testWebs,

                                  testWind, testTreeSway, testThirdBiome, testSnowLoad, testSnowMesh, testSnowFalls,

                                  testBreakers, testRunUp, testWetBeach, testHeapsAtSea,
    };
    const int32_t part = argc > 2 ? std::atoi(argv[1]) : 0, parts = argc > 2 ? std::max(std::atoi(argv[2]), 1) : 1;
    for (size_t i = part; i < TESTS.size(); i += parts) TESTS[i]();
    std::printf("%u failed\n", failures);
    return failures == 0 ? 0 : 1;
}
