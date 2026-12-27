//
// Created by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-27.
//

// CPU tests of the terrain surface, the continents, the halls and the placement: fast paths against plain searches,
// results against known values.
#include <cmath>
#include <cstdio>
#include <random>
#include "terrain/Density.hpp"
#include "app/WeatherCycle.hpp"
#include "terrain/RegionSearch.hpp"
#include "terrain/SeaWaves.hpp"
#include "vegetation/DripstonePlacement.hpp"
#include "vegetation/PlantPlacement.hpp"
#include "vegetation/RuinPlacement.hpp"
#include "vegetation/TreeGenerator.hpp"

using namespace merutilm::biome;

namespace {
    int failures = 0;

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
        for (int i = 0; i < 12; ++i) {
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
            for (int i = 0; i < 200; ++i) {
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

        constexpr glm::vec2 LAKE = {327658, -2642185}; // on a plateau
        const calc::InlandWater middle = calc::inland_water(LAKE, 1337);
        bool level = middle.kind == calc::InlandWater::LAKE && calc::continent(LAKE, 1337).plateau == 5000.0f;
        for (int i = 0; i < 64; ++i) {
            const glm::vec2 offset = glm::vec2(i % 8 - 4, i / 8 - 4) * 20.0f;
            const calc::InlandWater water = calc::inland_water(LAKE + offset, 1337);
            level = level && (water.kind != calc::InlandWater::LAKE || water.level == middle.level);
        }
        check(level, "a lake on a plateau is level");
    }

    /** Halls exist at depth and stay closed near the surface, whatever the zone. */
    void testHalls() {
        std::mt19937 random(2);
        const auto coordinate = [&random] { return static_cast<float>(random() % 60000) - 30000.0f; };
        int deep = 0, shallow = 0;
        for (int i = 0; i < 200000; ++i) {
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
            for (unsigned t = 0; t < std::clamp(std::thread::hardware_concurrency(), 1u, 8u); ++t) {
                threads.emplace_back([&] {
                    for (uint32_t b = next++; b < count; b = next++) {
                        const auto target = static_cast<Biome>(b);
                        const auto spot = target == Biome::EXTREME ? std::nullopt : findBiomeSpot(SEED, {0.0f, 0.0f}, target, 1.7f);
                        found[b] = spot.has_value() || target == Biome::EXTREME;
                        if (!spot || target == Biome::ALPINE) continue;
                        const glm::vec2 xz = {spot->eye.x, spot->eye.z};
                        const calc::TerrainColumn column = calc::terrain_column(xz, SEED);
                        const BiomeSample there = climate::sample(climate::climate_column(xz, SEED), column.height, 1.0f, column.water);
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

    /** The border between two zones is about 1 km wide, and the ground has no steps where the relief of a zone begins. */
    void testBorders() {
        std::vector<float> widths;
        float largest = 0.0f;
        for (int line = 0; line < 12; ++line) {
            const float z = static_cast<float>(line) * 23000.0f - 130000.0f;
            constexpr float STEP = 20.0f;
            int mixed = 0;
            for (int i = 0; i < 8000; ++i) {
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
        using Weather = SimSettings::World::Weather;
        constexpr float STEP = 0.25f;
        bool storms = true, steady = true, calm = true;
        for (const uint32_t seed: {1337u, 3806370u, 1u, 7u}) {
            for (int block = 0; block < 6; ++block) {
                int count = 0;
                for (int k = 0; k < 3; ++k) count += WeatherCycle::target((3 * block + k + 0.7) * WeatherCycle::PERIOD, seed) > 0.95f;
                storms = storms && count == 1;
                calm = calm && WeatherCycle::target((3 * block + 0.2) * WeatherCycle::PERIOD, seed) == 0.0f;
            }
            WeatherCycle weather;
            weather.update(0.0f, 0.0, seed, Weather::CYCLE);
            float level = weather.getLevel(), sea = weather.getSea(), highest = 0;
            for (int i = 1; i < static_cast<int>(3.0 * WeatherCycle::PERIOD / STEP); ++i) {
                weather.update(STEP, i * STEP, seed, Weather::CYCLE);
                steady = steady && std::abs(weather.getLevel() - level) < 0.01f && std::abs(weather.getSea() - sea) < 0.01f;
                level = weather.getLevel();
                sea = weather.getSea();
                highest = std::max(highest, sea);
            }
            storms = storms && highest > 0.99f;
        }

        // m between the highest and the lowest water at a place
        const auto range = [](const float depth, const float sea) {
            float low = 0, high = 0;
            for (int i = 0; i < 2400; ++i) {
                const float y = calc::sea_height({300.0f, -80.0f}, 0.25f * static_cast<float>(i), depth, sea);
                low = std::min(low, y);
                high = std::max(high, y);
            }
            return high - low;
        };
        check(storms, "one storm in three periods");
        check(calm, "fair weather between them");
        check(steady, "the weather and the sea change without jumps");
        check(range(200.0f, 1.0f) > 13.0f && range(200.0f, 1.0f) < 19.0f, "waves of about 15 m in a storm");
        check(range(200.0f, 0.0f) < 1.5f, "low waves in fair weather");
        check(range(6.0f, 1.0f) < 6.0f, "shallow water lowers the waves");
    }

    /** The rivers fall over their steps and are level everywhere else. */
    void testWaterfalls() {
        bool found = true, same = true, wet = true, smooth = true;
        int falls = 0;
        for (const uint32_t seed: {1337u, 3806370u, 1u, 7u}) {
            const auto nearest = nearestWaterfall(seed, {0.0f, 0.0f}, 80000.0f);
            found = found && nearest && findWaterfall(seed, {0.0f, 0.0f}, 1.7f);
            if (!nearest) continue;
            const std::vector<Waterfall> around = waterfallsNear(seed, nearest->lip, 4000.0f);
            falls += static_cast<int>(around.size());
            for (const Waterfall &fall: around) {
                // the search from elsewhere finds the same ones
                const std::vector<Waterfall> again = waterfallsNear(seed, fall.lip + glm::vec2(310.0f, -170.0f), 1000.0f);
                same = same && std::ranges::any_of(again, [&](const Waterfall &other) { return glm::distance(other.lip, fall.lip) < 0.1f; });
                const calc::TerrainColumn above = calc::terrain_column(fall.lip + fall.upstream * 12.0f, seed);
                const calc::TerrainColumn below = calc::terrain_column(fall.lip - fall.upstream * (calc::fall_reach(fall.drop()) + 10.0f), seed);
                wet = wet && above.height < fall.upper && below.height < fall.lower && std::abs(above.water.level - below.water.level) > 0.9f * fall.drop();

                // no other step within the next 60 m upstream
                calc::RiverPoint at = {fall.lip, fall.upstream};
                float before = fall.upper;
                for (float along = 14.0f; along < 60.0f; along += 2.0f) {
                    const glm::vec2 next = fall.lip + fall.upstream * along;
                    at = calc::river_centre(next, calc::river_offset(next, seed), seed);
                    const float level = calc::terrain_column(at.xz, seed).water.level;
                    smooth = smooth && std::abs(level - before) < 0.5f;
                    before = level;
                }
            }
        }
        std::printf("       %d waterfalls around the nearest ones\n", falls);
        check(found, "every seed has a waterfall and a place to look at it");
        check(same, "a waterfall does not depend on where the search starts");
        check(wet, "water above and below the falls");
        check(smooth, "no step in a river outside of its falls");
    }

    /** The entrances of the teleport menu: a way of 150 m into the rock, below a wall that leans out in many places. */
    void testCliffs() {
        bool found = true, open = true;
        int steep = 0, leaning = 0;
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
        std::printf("       %d of %d crossings of the walls lean out\n", leaning, steep);
        check(found, "every seed has a cave entrance");
        check(open, "the way into the caves is open");
        check(leaning > 100, "cliffs lean out beyond 90 degrees");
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

    void testPlacement() {
        checkPlacement(placePlants(1337, {591, 230}, false), 19, 17.306, "trees of a swamp cell at a border");
        checkPlacement(placePlants(1337, {-131, -532}, true), 24, 17.522, "shrubs of a peat cell");
        const auto stones = placeDripstones(1337, {24, -6, -286});
        checkPlacement(stones, 418, -360.790, "dripstones of a limestone cell");
        bool rooted = true;
        for (const Dripstone &d: stones) {
            // the root end lies in the rock; fine density, so allow the relief the 2 m grid cannot hold
            rooted = rooted && calc::terrain_density(glm::vec3(d.position), 1337) > -0.5f;
        }
        check(rooted, "dripstone roots lie in the rock");
    }

    /** Every stone of the ruins stands in the ground, lies on it, or rests on the standing ones; no tree among them. */
    void testRuins() {
        int sites = 0;
        size_t stones = 0;
        bool grounded = true, clear = true;
        for (int x = -12; x < 12; ++x) {
            for (int z = -12; z < 12; ++z) {
                const auto site = ruinSite(1337, {x, z});
                if (!site) continue;
                ++sites;
                const glm::ivec2 from = glm::floor((site->centre - double(site->radius)) / PLANT_CELL);
                const glm::ivec2 to = glm::floor((site->centre + double(site->radius)) / PLANT_CELL);
                for (int cz = from.y; cz <= to.y; ++cz) {
                    for (int cx = from.x; cx <= to.x; ++cx) {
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
        std::printf("       %d sites in 576 grid cells, %zu stones\n", sites, stones);
        check(sites > 0 && stones > 0, "there are ruins");
        check(grounded, "the stones of the ruins touch the ground or lie on the others");
        check(clear, "no trees in the ruins");
    }
} // namespace

int main() {
    testSurface();
    testContinent();
    testHalls();
    testCliffs();
    testWaterfalls();
    testBiomes();
    testBorders();
    testWeather();
    testPlacement();
    testRuins();
    std::printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
