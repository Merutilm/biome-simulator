//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Tests of the group "life": insects, small movements of the mammals, and the traces that animals leave.

#pragma once
#include <array>
#include <cinttypes>
#include <future>
#include <map>
#include "terrain/Trails.hpp"
#include "vegetation/BurrowPlacement.hpp"
#include "vegetation/NestPlacement.hpp"
#include "vegetation/TraceMeshes.hpp"
#include "vegetation/TreeGenerator.hpp"
#include "vegetation/Webs.hpp"
#include "wildlife/Insects.hpp"
#include "wildlife/WildlifeMath.hpp"

namespace {
    /** Insects live where flowers or still water are, at the right time and in good weather, and fly by finite steps. */
    void testInsects() {
        constexpr uint32_t SEED = 1337;
        constexpr float FRAME = 1.0f / 30.0f;

        // a flower meadow, the reeds beside a lake, a desert
        struct Place {
            const char *name;
            glm::vec2 at;
            bool flowers;
        };
        constexpr std::array PLACES = {Place{"flower meadow", {-76876.0f, -45690.0f}, true}, Place{"oasis", {-49325.0f, -184071.0f}, false}, Place{"sea", {300.0f, 90000.0f}, false}};
        bool finite = true, few = true, sorted = true, above = true, quiet = true;
        size_t butterflies = 0, elsewhere = 0, dragonflies = 0, moths = 0;
        std::vector<double> spent;
        float fastest = 0;
        for (Place place: PLACES) {
            Insects insects;
            for (int32_t i = 0; i < 400 && std::string_view(place.name) == "oasis"; ++i) {
                // beside the water
                const Insects::Patch patch = Insects::born(glm::ivec2(place.at / 14.0f) + glm::ivec2(i % 20 - 10, i / 20 - 10), SEED);
                if (patch.waters.size() > 3) place.at = (glm::vec2(patch.cell) + 0.5f) * 14.0f;
            }
            const glm::dvec3 camera = {place.at.x, calc::surface_height(place.at.x, place.at.y, SEED) + 1.7, place.at.y};
            std::vector<Animal> animals;
            const auto live = [&](const uint32_t frames, const float sun, const float storm, const float rain, const bool lamp, const double from) {
                insects.notice({.forward = {0, 0, 1}, .rain = rain, .lamp = lamp});
                for (uint32_t i = 0; i < frames; ++i) {
                    if (from == 0.0 && i < 40) std::this_thread::sleep_for(std::chrono::milliseconds(15));
                    const auto start = std::chrono::steady_clock::now();
                    animals.clear();
                    insects.update(FRAME, from + FRAME * i, SEED, {.camera = camera, .sun = sun, .storm = storm});
                    insects.addTo(animals);
                    spent.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
                    sorted = sorted && std::ranges::is_sorted(animals, {}, &Animal::kind);
                    few = few && animals.size() <= Insects::MAX_INSECTS;
                    for (const Animal &one: animals) {
                        fastest = std::max(fastest, glm::length(one.velocity));
                        finite = finite && std::isfinite(one.at.x + one.at.y + one.at.z + one.yaw + one.pitch + one.roll + one.phase + one.scale + one.folded) && glm::length(one.velocity) < 9.0f;
                    }
                }
            };
            const auto count = [&](const AnimalKind kind) { return static_cast<size_t>(std::ranges::count(animals, kind, &Animal::kind)); };
            live(1800, 0.7f, 0.0f, 0.0f, false, 0.0);
            (place.flowers ? butterflies : elsewhere) += count(AnimalKind::BUTTERFLY);
            dragonflies += count(AnimalKind::DRAGONFLY);
            for (const Animal &one: animals) {
                const glm::vec2 xz = {static_cast<float>(one.at.x), static_cast<float>(one.at.z)};
                const float ground = calc::surface_height(xz.x, xz.y, SEED);
                above = above && one.at.y > ground - 0.1 && one.at.y < ground + 6.0;
            }

            // rain, a gale, then night with a lamp
            live(600, 0.7f, 0.0f, 0.6f, false, 60.0);
            quiet = quiet && animals.empty();
            live(600, 0.7f, 0.9f, 0.0f, false, 80.0);
            quiet = quiet && animals.empty();
            live(900, -0.4f, 0.0f, 0.0f, true, 100.0);
            quiet = quiet && count(AnimalKind::BUTTERFLY) + count(AnimalKind::BEE) + count(AnimalKind::DRAGONFLY) == 0;
            moths += count(AnimalKind::MOTH);
        }

        // the median: other programs take the processor away now and then
        std::ranges::nth_element(spent, spent.begin() + static_cast<ptrdiff_t>(spent.size() / 2));
        const double median = spent[spent.size() / 2];
        std::printf("       %zu butterflies in flowers, %zu elsewhere, %zu dragonflies, %zu moths, at most %.1f m/s; an update takes %.3f ms\n", butterflies, elsewhere, dragonflies, moths, fastest, median);
        check(butterflies > 0 && butterflies <= 14 && elsewhere == 0, "butterflies live where flowers are, a few of them");
        check(dragonflies > 0, "dragonflies fly over still water");
        check(moths >= 2, "moths come to the lamp at night");
        check(quiet, "no insect flies in the rain, in a gale or at the wrong time of the day");
        check(finite, "insects move by finite steps");
        check(few && sorted, "insects are few enough and sorted by kind");
        check(above, "insects fly above the ground");
        check(median < 0.1, "insects take less than 0.1 ms");
    }

    /** The small movements are rare, short and smooth, and the lids close. */
    void testFidgets() {
        bool shares = true, smooth = true, shuts = true;
        constexpr std::array<glm::vec2, 5> RHYTHMS = {{{2.7f, 0.26f}, {6.5f, 0.24f}, {4.3f, 0.8f}, {32.0f, 0.9f}, {4.7f, 0.20f}}};
        for (const glm::vec2 rhythm: RHYTHMS) {
            uint32_t moving = 0;
            constexpr uint32_t STEPS = 200000;
            for (uint32_t i = 0; i < STEPS; ++i) moving += fidget(0.05f * static_cast<float>(i), 7.3f, 5, rhythm.x, rhythm.y) > 0.0f ? 1 : 0;
            const float share = static_cast<float>(moving) / STEPS;
            shares = shares && std::abs(share * rhythm.x / rhythm.y - 1.0f) < 0.2f;
        }
        for (size_t kind = 0; kind < MAMMALS; ++kind) {
            const MammalRig &rig = MammalRig::of(static_cast<Mammal>(kind));
            MammalRig::Pose last = rig.pose({.time = 100.0f, .luck = 3.0f, .flies = 1.0f});
            float farthest = 0, closed = 0;
            for (uint32_t i = 1; i < 3600; ++i) {
                const MammalRig::State state = {.time = 100.0f + static_cast<float>(i) / 60.0f, .luck = 3.0f, .flies = 1.0f};
                const MammalRig::Pose pose = rig.pose(state);
                for (size_t bone = 0; bone < BONES; ++bone) {
                    const glm::mat3 turned = glm::transpose(last[bone].turn) * pose[bone].turn;
                    farthest = std::max(farthest, std::acos(std::clamp(0.5f * (turned[0][0] + turned[1][1] + turned[2][2] - 1.0f), -1.0f, 1.0f)));
                }
                closed = std::max(closed, MammalRig::lidsOf(state));
                last = pose;
            }
            smooth = smooth && std::isfinite(farthest) && farthest < 0.45f;
            shuts = shuts && closed > 0.85f;
            if (farthest >= 0.45f) std::printf("       %s turns a bone by %.2f rad in a frame\n", planOf(static_cast<Mammal>(kind)).name.data(), farthest);
        }
        check(shares, "small movements take the share of the time that they should");
        check(smooth, "small movements are smooth");
        check(shuts, "every mammal blinks within a minute");
    }

    /** A herd beside a lake goes to the bank, its lips reach the water, and nobody walks on the bed under it. */
    void testDrinking() {
        constexpr uint32_t SEED = 1337;
        constexpr float FRAME = 1.0f / 20.0f;

        // beside rivers and lakes, found by their reeds, meadows and oases, a swamp, and a savanna with elephants
        constexpr std::array PLACES = {glm::vec2(-67160.0f, -220350.0f), glm::vec2(-71537.0f, -38919.0f), glm::vec2(-49325.0f, -184071.0f), glm::vec2(-57549.0f, -54462.0f),
                                       glm::vec2(-91510.0f, -177805.0f)};
        uint32_t drinks = 0, wrong = 0, seen = 0, sunk = 0, grazes = 0, trunks = 0, dry = 0, pairs = 0;
        float worst = 0;
        for (const glm::vec2 place: PLACES) {
            Herds herds;
            const glm::dvec3 camera = {place.x, calc::surface_height(place.x, place.y, SEED) + 60.0, place.y};
            settle(herds, SEED, camera);
            for (uint32_t i = 0; i < 9000; ++i) {
                herds.update(FRAME, SEED, {.camera = camera, .speed = 0, .sun = 0.6f});
                if (i % 20 != 0) continue;
                for (const Beast &beast: herds.getBeasts()) {
                    // closer than half of the height of their hips
                    pairs += static_cast<uint32_t>(std::ranges::count_if(herds.getBeasts(), [&](const Beast &other) {
                        return &other < &beast && other.mammal == beast.mammal && glm::distance(other.at, beast.at) < 0.5f * planOf(beast.mammal).pelvis.y * beast.scale;
                    }));
                    const calc::TerrainColumn column = calc::terrain_column({static_cast<float>(beast.at.x), static_cast<float>(beast.at.z)}, SEED);
                    const bool wet = column.water.kind != calc::InlandWater::NONE && column.water.kind != calc::InlandWater::LAVA && column.water.weight > 0.0f;
                    ++seen;
                    if (wet && column.water.level - calc::surface_height(column, SEED) > 0.5f * planOf(beast.mammal).pelvis.y * beast.scale + 0.15f) ++sunk;
                    const float deep = calc::water_level(column, calc::surface_height(column, SEED), SEED) - static_cast<float>(beast.at.y);
                    grazes += beast.drinks < 0.05f && beast.head > 0.95f && beast.speed == 0.0f && deep > 0.15f ? 1 : 0;
                    if (beast.drinks > 0.95f && beast.head > 0.97f && !planOf(beast.mammal).trunk.empty()) {
                        // its trunk hangs for more than half of the time
                        uint32_t dipped = 0;
                        for (uint32_t k = 0; k < 20; ++k) {
                            const MammalRig::Pose pose = MammalRig::of(beast.mammal).pose(beast.stateAt(0.42f * static_cast<float>(k)));
                            const glm::vec3 tip = pose[static_cast<size_t>(Bone::TRUNK_TIP)](planOf(beast.mammal).trunk.back()) * beast.scale;
                            const glm::vec2 at = glm::vec2(beast.at.x, beast.at.z) + tip.z * glm::vec2(std::sin(beast.yaw), std::cos(beast.yaw));
                            const float level = beast.water * beast.scale;
                            dipped += tip.y < level && tip.y > level - 0.2f && calc::surface_height(at.x, at.y, SEED) < static_cast<float>(beast.at.y) + level ? 1 : 0;
                        }
                        ++trunks;
                        dry += dipped < 9 ? 1 : 0;
                    }
                    if (beast.drinks < 0.95f || beast.head < 0.97f || !planOf(beast.mammal).trunk.empty()) continue;
                    const MammalRig::Pose pose = MammalRig::of(beast.mammal).pose(beast.stateAt(0.0f));
                    const float mouth = pose[static_cast<size_t>(Bone::HEAD)](planOf(beast.mammal).muzzle()).y * beast.scale, off = mouth - beast.water * beast.scale;
                    worst = std::max(worst, std::abs(off));
                    ++drinks;
                    wrong += off > 0.09f || off < -0.05f ? 1 : 0;
                }
            }
        }
        std::printf("       %u of %u looks at drinking animals, mouth at most %.2f m off the water; %u stood too deep\n", drinks, seen, worst, sunk);
        check(drinks > 0, "animals drink");
        std::printf("       %u of %u looks at trunks found them out of the water\n", dry, trunks);
        check(trunks > 0, "elephants drink");
        check(dry * 10 <= trunks, "their trunks hang in the water");
        check(wrong * 20 <= drinks, "their lips touch the water");
        std::printf("       %u times one stood in another one\n", pairs);
        check(pairs * 1000 <= seen, "they do not stand in each other");
        check(sunk * 200 <= seen, "nobody walks on the bed of a river");
        check(grazes * 500 <= seen, "nobody grazes under water");
    }

    /** Rings run away from the mouths and trunks that are in the water, from no others, and animals drink near someone who stands still. */
    void testRings() {
        constexpr uint32_t SEED = 1337;
        constexpr float FRAME = 1.0f / 20.0f;

        // deer at a pond 20 m from someone on the ground, and elephants far below
        uint32_t rings = 0, trunks = 0, wrong = 0, gone = 0;
        double first = 1e9;
        for (const bool elephants: {false, true}) {
            const glm::dvec2 place = elephants ? glm::dvec2(-91510.0, -177805.0) : glm::dvec2(-71515.5, -39071.4);
            const double above = elephants ? 200.0 : 1.7;
            glm::dvec3 camera = {place.x, calc::surface_height(static_cast<float>(place.x), static_cast<float>(place.y), SEED) + above, place.y};
            Herds herds;
            settle(herds, SEED, camera);
            for (uint32_t i = 0; i < 12000; ++i) {
                const float time = FRAME * static_cast<float>(i);
                herds.update(FRAME, SEED, {.camera = camera, .speed = 0, .sun = 0.6f, .time = time});
                const auto drinking = std::ranges::find_if(herds.getBeasts(), [&](const Beast &beast) { return beast.drinks > 0.5f && !planOf(beast.mammal).trunk.empty() == elephants; });
                if (elephants && drinking != herds.getBeasts().end()) camera = {drinking->at.x, camera.y, drinking->at.z};
                for (const Herds::Drinker &drinker: herds.getDrinkers()) {
                    gone += drinker.over > Herds::RINGS_LAST ? 1 : 0;
                    if (drinker.over > 0.0f || i % 5 != 0) continue;
                    if (!elephants) first = std::min(first, static_cast<double>(time));

                    // the lowest mouth or trunk beside it
                    float lowest = 1e9f;
                    bool trunk = false;
                    for (const Beast &beast: herds.getBeasts()) {
                        const MammalPlan &plan = planOf(beast.mammal);
                        if (glm::distance(glm::dvec2(beast.at.x, beast.at.z), drinker.at) > 2.0 * beast.scale * plan.muzzle().z + 1.0) continue;
                        const bool long0 = !plan.trunk.empty();
                        const MammalRig::Pose pose = MammalRig::of(beast.mammal).pose(beast.stateAt(time));
                        const float y = static_cast<float>(beast.at.y) + beast.scale * pose[static_cast<size_t>(long0 ? Bone::TRUNK_TIP : Bone::HEAD)](long0 ? plan.trunk.back() : plan.muzzle()).y;
                        trunk = y < lowest ? long0 : trunk;
                        lowest = std::min(lowest, y);
                    }
                    ++rings;
                    trunks += trunk ? 1 : 0;
                    wrong += lowest > drinker.level + 0.12f ? 1 : 0;
                }
            }
        }
        std::printf("       %u looks at rings, %u of trunks, %u without a mouth in the water; the first drink 20 m from someone who stands still after %.0f s\n", rings, trunks, wrong, first);
        check(rings > 100 && trunks > 20, "rings run away from mouths and trunks");
        check(wrong * 50 <= rings && gone == 0, "no rings without a mouth in the water");
        check(first < 420.0, "animals drink near someone who stands still");
    }

    /** A herd that is driven toward the sea, a lake or the edge of a cliff above them runs along it, not into it. */
    void testFleeing() {
        constexpr uint32_t SEED = 1337;
        constexpr float FRAME = 1.0f / 20.0f;

        // water with a herd beside it: the sea under a cliff three times, a beach, a lake, a river
        constexpr std::array WATERS = {glm::dvec2(-157588.0, -118966.0), glm::dvec2(-181343.0, 13113.0), glm::dvec2(-41610.0, -153704.0), glm::dvec2(88166.0, -118420.0),
                                       glm::dvec2(-38970.0, 61820.0), glm::dvec2(195625.0, -192131.0)};
        struct Count {
            uint32_t runs = 0, sunk = 0;
        };
        const auto chase = [&](const glm::dvec2 water) {
            Herds herds;
            Count count;
            glm::dvec3 camera = {water.x, 300.0, water.y};
            settle(herds, SEED, camera);
            for (uint32_t i = 0; i < 1000; ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(8));
                herds.update(FRAME, SEED, {.camera = camera, .speed = 7.0f, .sun = 0.6f});
                if (i % 5 != 0 || herds.getBeasts().empty()) continue;

                // the person walks behind the one that is the closest to the water
                const auto off = [&](const Beast &beast) { return glm::distance(glm::dvec2(beast.at.x, beast.at.z), water); };
                const Beast &next = *std::ranges::min_element(herds.getBeasts(), {}, off);
                const glm::dvec2 at = {next.at.x, next.at.z}, behind = at + 8.0 * glm::normalize(at - water + 1e-3);
                if (off(next) < 200.0) camera = {behind.x, calc::surface_height(static_cast<float>(behind.x), static_cast<float>(behind.y), SEED) + 1.7, behind.y};
                for (const Beast &beast: herds.getBeasts()) {
                    if (off(beast) > 200.0) continue;
                    const calc::TerrainColumn column = calc::terrain_column({static_cast<float>(beast.at.x), static_cast<float>(beast.at.z)}, SEED);

                    // from where it stands, not from the ground under its middle: at the edge of a cliff that is the bed of the sea already
                    const float deep = std::max(calc::water_level(column, calc::surface_height(column, SEED), SEED), 0.0f) - static_cast<float>(beast.at.y);
                    count.runs += beast.speed > 2.5f ? 1 : 0;
                    count.sunk += deep > 0.5f * planOf(beast.mammal).pelvis.y * beast.scale + 0.15f ? 1 : 0;
                }
            }
            return count;
        };
        std::vector<std::future<Count>> chases;
        for (const glm::dvec2 water: WATERS) chases.push_back(std::async(std::launch::async, chase, water));
        uint32_t runs = 0, sunk = 0, places = 0;
        for (std::future<Count> &one: chases) {
            const Count count = one.get();
            runs += count.runs;
            sunk += count.sunk;
            places += count.runs > 0 ? 1 : 0;
        }
        std::printf("       %u looks at running animals at %u places, %u times one was in deep water\n", runs, places, sunk);
        check(places >= 5, "herds flee beside the water");
        check(sunk * 500 <= runs, "nobody flees into the sea or a lake");
    }

    /** When the river beside a herd rises, all of it leaves the land that the water covers. */
    void testRisingRiver() {
        constexpr uint32_t SEED = 1337;
        constexpr float FRAME = 1.0f / 20.0f;
        constexpr std::array PLACES = {glm::vec2(-7939.0f, 35587.0f), glm::vec2(3378.0f, 25422.0f)};

        // s, in which the river rises as in a storm, and in which the last ones may find a way out
        constexpr float RISES = 300.0f, LEAVES = 40.0f;
        uint32_t seen = 0, reached = 0, sunk = 0;
        for (const glm::vec2 place: PLACES) {
            Herds herds;
            const glm::dvec3 camera = {place.x, calc::surface_height(place.x, place.y, SEED) + 30.0, place.y};
            settle(herds, SEED, camera);
            calc::FloodField flood = {.first = glm::ivec2(glm::floor(place / calc::FloodField::CELL)) - 1};
            std::vector<glm::dvec2> homes;
            for (const Beast &beast: herds.getBeasts()) homes.emplace_back(beast.at.x, beast.at.z);
            for (float time = 0; time < RISES + LEAVES; time += FRAME) {
                flood.corners.fill(glm::vec2(std::min(time / RISES, 1.0f)));
                herds.update(FRAME, SEED, {.camera = camera, .speed = 0, .sun = 0.6f, .flood = flood});
            }
            const auto depthAt = [&](const glm::dvec2 at) { return NearGround::lookAt(at, SEED, flood).water - NearGround::lookAt(at, SEED).height; };
            for (const glm::dvec2 home: homes) reached += depthAt(home) > 0.3f;
            for (const Beast &beast: herds.getBeasts()) {
                if (glm::distance(glm::dvec2(beast.at.x, beast.at.z), glm::dvec2(camera.x, camera.z)) > 100.0) continue;
                ++seen;
                sunk += depthAt({beast.at.x, beast.at.z}) > 0.5f * planOf(beast.mammal).pelvis.y * beast.scale + 0.2f;
            }
        }
        std::printf("       %u animals beside rising rivers, the water reached the places of %u, %u stand in it\n", seen, reached, sunk);
        check(seen > 10 && reached > 0 && sunk * 20 <= seen, "animals leave the land that a flood covers");
    }

    /** Calm animals on broken, steep ground find a way on: nobody turns round and round on the same spot. */
    void testCircling() {
        constexpr uint32_t SEED = 1337;
        constexpr float FRAME = 1.0f / 30.0f, LAPS = 12.0f;
        struct Track {
            glm::dvec2 anchor = {};
            float yaw = 0;
            float turned = 0;
            uint32_t frames = 0;
        };

        // far below the camera live wolves and others between rocks
        Herds herds;
        const glm::dvec3 camera = {-183760.0, 2000.0, -57640.0};
        settle(herds, SEED, camera);
        std::vector<Track> tracks(herds.getBeasts().size());
        uint32_t seen = 0, circling = 0;
        for (uint32_t i = 0; i < 9000; ++i) {
            herds.update(FRAME, SEED, {.camera = camera, .speed = 0, .sun = 0.6f});
            const std::vector<Beast> &beasts = herds.getBeasts();
            for (size_t k = 0; k < beasts.size() && beasts.size() == tracks.size(); ++k) {
                Track &track = tracks[k];
                const glm::dvec2 at = {beasts[k].at.x, beasts[k].at.z};
                track.turned += i > 0 ? std::abs(std::remainder(beasts[k].yaw - track.yaw, 6.2831853f)) : 0.0f;
                track.yaw = beasts[k].yaw;
                ++track.frames;
                ++seen;
                if (i > 0 && glm::distance(at, track.anchor) < 1.5 * beasts[k].scale && track.frames < 900) continue;
                circling += track.turned > LAPS ? track.frames : 0;
                track = {.anchor = at, .yaw = beasts[k].yaw};
            }
        }
        std::printf("       %zu animals, in circles for %.2f %% of their time\n", tracks.size(), 100.0 * circling / std::max(seen, 1u));
        check(tracks.size() > 20 && circling * 100ull < seen, "nobody walks in circles on steep ground");
    }

    /** Nobody stands in a boulder, a log or a trunk, and a herd that is chased through a forest full of them gets on. */
    void testObstacles() {
        constexpr uint32_t SEED = 1337;
        constexpr float FRAME = 1.0f / 30.0f;

        // the blocks are as large as what is drawn
        uint32_t points = 0, outside = 0, blocks = 0;
        const auto inside = [](const glm::dvec2 &at, const std::vector<Obstacles::Block> &all, const double more) {
            return std::ranges::any_of(all, [&](const Obstacles::Block &block) {
                const glm::dvec2 line = block.to - block.from;
                const double part = glm::dot(line, line) > 1e-9 ? std::clamp(glm::dot(at - block.from, line) / glm::dot(line, line), 0.0, 1.0) : 0.0;
                return glm::distance(at, block.from + part * line) < block.radius + more;
            });
        };
        const glm::ivec2 taiga = glm::floor(glm::dvec2(-10440.0, -84130.0) / PLANT_CELL);
        const std::vector<Obstacles::Block> known = Obstacles::blocksIn(SEED, taiga);
        blocks += static_cast<uint32_t>(known.size());
        for (const bool understory: {false, true}) {
            for (const Plant &plant: placePlants(SEED, taiga, understory)) {
                const TreeSpecies &species = defaultSpecies()[plant.species];
                if (species.archetype != TreeArchetype::ROCK && species.archetype != TreeArchetype::LOG) continue;
                const VegetationMesh mesh = generateTree(species, SEED, plant.species, plant.variant, 1);
                const double c = std::cos(plant.yaw), s = std::sin(plant.yaw);
                if (mesh.height * plant.scale < 0.45f) continue;
                for (const VegetationVertex &v: mesh.vertices) {
                    if (v.position.y * plant.scale < 0.25f) continue;
                    const glm::dvec2 at = {c * v.position.x + s * v.position.z, c * v.position.z - s * v.position.x};
                    ++points;
                    outside += inside(glm::dvec2(plant.position.x, plant.position.z) + static_cast<double>(plant.scale) * at, known, 0.15) ? 0 : 1;
                }
            }
        }
        std::printf("       %u blocks in a cell of the taiga; %u of %u points of stones and logs lie outside of them\n", blocks, outside, points);
        check(points > 300 && outside * 40 <= points, "the obstacles are as large as the stones and logs");

        // among trees and boulders, left alone and chased
        uint32_t seen = 0, stuck = 0, elsewhere = 0;

        // in the forest, and between the rocks of a mountain
        std::array<uint32_t, 2> runs = {}, held = {};
        for (const bool chased: {false, true}) {
            for (const uint32_t rocks: {0u, 1u}) {
                const glm::dvec2 place = rocks == 0 ? glm::dvec2(-10440.0, -84130.0) : glm::dvec2(-183760.0, -57640.0);
                Herds herds;
                std::map<std::pair<int32_t, int32_t>, std::vector<Obstacles::Block>> cells;
                glm::dvec3 camera = {place.x, calc::surface_height(static_cast<float>(place.x), static_cast<float>(place.y), SEED) + 45.0, place.y};
                settle(herds, SEED, camera);
                std::map<float, std::pair<glm::dvec2, float>> before;
                for (uint32_t i = 0; i < 2400; ++i) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(i < 600 ? 8 : 4));
                    if (chased && i > 300 && !herds.getBeasts().empty()) {
                        const Beast &next = *std::ranges::min_element(herds.getBeasts(), {}, [&](const Beast &beast) { return glm::distance(beast.at, camera); });
                        const glm::dvec2 way = glm::dvec2(next.at.x - camera.x, next.at.z - camera.z);
                        camera += std::min(7.0 * FRAME / std::max(glm::length(way), 1e-3), 1.0) * glm::dvec3(way.x, 0.0, way.y);
                        camera.y = next.at.y + 1.7;
                    }
                    herds.update(FRAME, SEED, {.camera = camera, .speed = chased ? 7.0f : 0.0f, .sun = 0.6f});
                    if (i < 600 || i % 15 != 0) continue;
                    for (const Beast &beast: herds.getBeasts()) {
                        if (std::hypot(beast.at.x - camera.x, beast.at.z - camera.z) > 60.0) continue;
                        const glm::dvec2 at = {beast.at.x, beast.at.z}, forward = {std::sin(beast.yaw), std::cos(beast.yaw)};
                        const glm::ivec2 cell = glm::floor(at / PLANT_CELL);
                        const auto found = cells.find({cell.x, cell.y});
                        const std::vector<Obstacles::Block> &near = found != cells.end() ? found->second : cells[{cell.x, cell.y}] = Obstacles::blocksIn(SEED, cell);
                        const MammalPlan &plan = planOf(beast.mammal);
                        ++seen;
                        bool touches = false;
                        for (const float z: {plan.spine.front().at.z, 0.0f, plan.muzzle().z}) touches = touches || inside(at + forward * static_cast<double>(z * beast.scale), near, 0.0);
                        stuck += touches ? 1 : 0;

                        // one that ran a quarter of a second ago: how slow it is now does not matter, a trunk may have stopped it
                        const auto last = before.find(beast.luck);
                        if (last != before.end() && last->second.second > 3.0f) {
                            const bool stays = glm::distance(last->second.first, at) < 0.4 * last->second.second * 15.0 * FRAME;

                            // the edge of a cliff or the shore turns it, too: then nothing stands beside it
                            const bool beside = inside(at, near, 1.5 + 0.5 * plan.muzzle().z * beast.scale);
                            ++runs[rocks];
                            held[rocks] += stays && beside ? 1 : 0;
                            elsewhere += stays && !beside ? 1 : 0;
                        }
                        before[beast.luck] = {at, beast.speed * beast.scale};
                    }
                }
            }
        }
        std::printf("       %u of %u looks at animals found one in a stone or a trunk; of the runners %u of %u in the forest and %u of %u between rocks were held by one, and %u by something else\n", stuck, seen, held[0], runs[0], held[1], runs[1], elsewhere);
        check(seen > 1000 && stuck * 500 <= seen, "nobody stands in a stone or a trunk");
        check(runs[0] > 100 && held[0] * 100 <= runs[0], "a herd that flees through a forest gets on");
        check(runs[1] > 50 && held[1] * 50 <= runs[1], "a herd that flees between rocks gets on");
    }

    /** Each plant on a point of which the shadow of an animal falls is marked, and hardly any that is far away from it. */
    void testAnimalShades() {
        std::minstd_rand random(5u);
        std::uniform_real_distribution<float> any(-1.0f, 1.0f);
        const auto vector = [&] { return glm::vec3(any(random), any(random), any(random)); };
        uint32_t shaded = 0, missed = 0, marked = 0;
        constexpr uint32_t COUNT = 400000;
        for (uint32_t i = 0; i < COUNT; ++i) {
            glm::vec3 sun = glm::normalize(vector() + glm::vec3(0, 0.9f, 0));
            sun.y = std::abs(sun.y);
            const float animal = 0.9f + 0.7f * any(random), wide = 2.2f + 2.0f * any(random);
            const glm::vec3 at = 20.0f * vector() * glm::vec3(1, 0.25f, 1), point = at + wide * vector() / std::sqrt(3.0f);
            const bool mark = besideAnimal(at, wide, animal, sun);
            marked += mark ? 1 : 0;

            // as mammalShadow in mammal_shades.glsl looks at a point
            const float ahead = std::max(-glm::dot(point, sun), 0.0f);
            const bool falls = (ahead < 9.0f * animal && glm::length(point + sun * ahead) < animal) || glm::length(point) < 1.58f * animal;
            shaded += falls ? 1 : 0;
            missed += falls && !mark ? 1 : 0;
        }
        std::printf("       %u of %u places beside an animal, %u not marked; %.1f %% of all plants marked\n", shaded, COUNT, missed, 100.0 * marked / COUNT);
        check(shaded > 500 && missed == 0, "every plant that an animal shades is marked");
        check(marked * 2 < COUNT, "plants far away from an animal are not marked");
    }

    /** At a run the ground carries the body for most of the time, and the feet come down one after the other. Only a hare flies. */
    void testGallop() {
        bool carried = true, inTurn = true;
        for (size_t i = 0; i < MAMMALS; ++i) {
            const auto mammal = static_cast<Mammal>(i);
            const MammalPlan &plan = planOf(mammal);
            float most = 0.0f, nearest = 1.0f;
            for (float speed = plan.gaits[1].speed; speed <= plan.gaits.back().speed; speed += 0.25f) {
                const GaitPlan gait = MammalRig::gaitAt(plan, speed);
                constexpr uint32_t STEPS = 500;
                uint32_t flies = 0;
                for (uint32_t k = 0; k < STEPS; ++k) {
                    const float phase = static_cast<float>(k) / STEPS;
                    flies += std::ranges::none_of(gait.starts, [&](const float start) { return phase - start - std::floor(phase - start) < gait.duty; }) ? 1 : 0;
                }
                most = std::max(most, static_cast<float>(flies) / STEPS);
                if (speed < 0.7f * plan.gaits.back().speed || plan.gaits.back().bounces > 1.0f) continue;
                for (size_t a = 0; a < 4; ++a) {
                    for (size_t b = 0; b < a; ++b) nearest = std::min(nearest, std::abs(wrapped(6.2831853f * (gait.starts[a] - gait.starts[b]))) / 6.2831853f);
                }
            }
            std::printf("       %s: up to %.0f %% of a cycle in the air, feet at least %.2f of one apart\n", plan.name.data(), 100.0f * most, nearest);
            if (mammal != Mammal::HARE) carried = carried && most < 0.5f;
            inTurn = inTurn && nearest > (mammal == Mammal::HARE ? 0.03f : 0.1f);
        }
        check(carried, "no running animal but the hare is in the air for half of the time");
        check(inTurn, "the feet of a gallop come down one after the other");
    }

    /** The mouth of one that grazes touches the ground, uphill and downhill, in a hollow and on a hump, and it is never in it. */
    void testGrazing() {
        float deepest = 1e9f, highest = -1e9f;
        bool stands = true;
        for (size_t i = 0; i < MAMMALS; ++i) {
            const auto mammal = static_cast<Mammal>(i);
            const MammalPlan &plan = planOf(mammal);
            if (!plan.trunk.empty() || plan.reach.browse > 0.0f) continue;
            for (float slope = -0.8f; slope < 0.85f; slope += 0.1f) {
                for (const float turf: {-0.03f, 0.0f, 0.05f}) {
                    MammalRig::Strain strain;
                    const float lies = turf * plan.pelvis.y;
                    const MammalRig::Pose pose = MammalRig::of(mammal).pose({.head = 1.0f, .slope = slope, .turf = lies}, &strain);
                    const glm::vec3 mouth = pose[static_cast<size_t>(Bone::HEAD)](plan.muzzle());
                    const float gap = (mouth.y - slope * mouth.z - lies - plan.head.back().high) / plan.pelvis.y;
                    deepest = std::min(deepest, gap);
                    highest = std::max(highest, gap);
                    stands = stands && strain.missed < 0.03f * plan.pelvis.y;
                }
            }
        }
        std::printf("       mouths %.3f to %.3f heights of the hips over the ground\n", deepest, highest);
        check(deepest > -0.02f && highest < 0.05f, "on any slope the mouth of one that grazes is at the ground");
        check(stands, "its feet stay where they are");
    }

    /** Near the camera each foot of a standing animal is on the ground as it is drawn, and a leg reaches it. */
    void testFeet() {
        constexpr uint32_t SEED = 1337;
        constexpr float FRAME = 1.0f / 60.0f, RAISED = 0.03f;

        // the leg follows its floor
        bool follows = true;
        for (size_t kind = 0; kind < MAMMALS; ++kind) {
            const MammalPlan &plan = planOf(static_cast<Mammal>(kind));
            const float up = RAISED * plan.pelvis.y;
            const MammalRig::Pose flat = MammalRig::of(static_cast<Mammal>(kind)).pose({}), raised = MammalRig::of(static_cast<Mammal>(kind)).pose({.floors = {up, 0, 0, up}});
            for (size_t leg = 0; leg < 4; ++leg) {
                const bool hind = leg >= 2, right = (leg & 1) != 0;
                const std::vector<LegPlan::Joint> &joints = (hind ? plan.hind : plan.fore).joints;
                const auto left = static_cast<Bone>(static_cast<size_t>(hind ? Bone::FEMUR : Bone::SCAPULA) + joints.size() - 2);
                const auto bone = static_cast<size_t>(right ? mirroredBone(left) : left);
                const glm::vec3 toe = joints.back().at * glm::vec3(right ? -1.0f : 1.0f, 1.0f, 1.0f);
                const float wanted = leg == 0 || leg == 3 ? up : 0.0f;
                follows = follows && std::abs(raised[bone](toe).y - flat[bone](toe).y - wanted) < 0.01f * plan.pelvis.y;
            }
        }
        check(follows, "a leg reaches the ground under its foot");

        // on hills
        Herds herds;
        DrawnGround ground(SEED);
        glm::dvec3 camera = {-10440.0, 860.0, -84130.0};
        settle(herds, SEED, camera);
        check(!herds.getBeasts().empty(), "a herd lives there");
        if (herds.getBeasts().empty()) return;
        camera = std::ranges::min_element(herds.getBeasts(), {}, [&](const Beast &beast) { return glm::distance(beast.at, camera); })->at;

        // so high above them that nobody runs away
        camera.y += 80.0;
        uint32_t feet = 0, off = 0;
        float worst = 0;
        for (uint32_t i = 0; i < 1500; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            herds.update(FRAME, SEED, {.camera = camera, .speed = 0, .sun = 0.6f});
            for (const Beast &beast: herds.getBeasts()) {
                if (i < 300 || i % 60 != 0 || beast.speed > 0.0f || std::hypot(beast.at.x - camera.x, beast.at.z - camera.z) > 38.0) continue;
                const std::array<glm::vec2, 4> places = MammalRig::of(beast.mammal).footing(beast.stateAt(0.0f));
                const glm::dvec2 forward = {std::sin(beast.yaw), std::cos(beast.yaw)}, left = {forward.y, -forward.x};
                for (size_t leg = 0; leg < 4; ++leg) {
                    const glm::vec2 foot = places[leg] * beast.scale;
                    const float drawn = ground.height(glm::dvec2(beast.at.x, beast.at.z) + left * static_cast<double>(foot.x) + forward * static_cast<double>(foot.y));
                    const float gap = std::abs(static_cast<float>(beast.at.y) + beast.slope * foot.y + beast.floors[leg] * beast.scale - drawn);
                    ++feet;
                    off += gap > 0.03f ? 1 : 0;
                    worst = std::max(worst, gap);
                }
            }
        }
        std::printf("       %u feet of standing animals, %u of them more than 3 cm off the drawn ground, at most %.3f m\n", feet, off, worst);
        check(feet > 40 && off * 50 <= feet, "animals stand on the ground as it is drawn");
    }

    /** trailOf in surface_cache.glsl reads the paths between texels of 1 m: it neither loses one nor sees one where the sign of the distance jumps. */
    void testTrailLookup() {
        constexpr uint32_t SEED = 1337;

        // TRAIL_NEAREST
        constexpr float NEAREST = 1.2f;
        std::mt19937 random(6);
        const auto coordinate = [&random] { return static_cast<float>(random() % 4000000) * 0.01f - 20000.0f; };
        uint32_t real = 0, lost = 0, invented = 0;
        for (uint32_t i = 0; i < 200000; ++i) {
            const glm::vec2 xz = {coordinate(), coordinate()}, corner = glm::floor(xz), part = xz - corner;
            float distance = 0, wear = 0, least = 1e9f;
            for (uint32_t k = 0; k < 4; ++k) {
                const glm::vec2 side = {static_cast<float>(k & 1u), static_cast<float>(k >> 1)};
                const calc::TrailPoint at = calc::trail_at(corner + side, SEED);
                const glm::vec2 near = glm::mix(1.0f - part, part, side);
                distance += near.x * near.y * at.distance;
                wear += near.x * near.y * at.wear;
                least = std::min(least, std::abs(at.distance));
            }
            const bool seen = wear > 0.1f && (least > NEAREST ? least : std::abs(distance)) < 0.3f;
            const calc::TrailPoint at = calc::trail_at(xz, SEED);
            const bool there = at.wear > 0.1f && std::abs(at.distance) < 0.15f;
            real += there ? 1 : 0;
            lost += there && !seen ? 1 : 0;
            invented += seen && std::abs(at.distance) > 1.0f ? 1 : 0;
        }
        std::printf("       %u points on paths, %u of them lost, %u seen where none is\n", real, lost, invented);
        check(real > 200 && lost * 50 <= real, "the texture keeps the paths");
        check(invented * 10 <= real, "and shows hardly any where none is");
    }

    /** The paths of the animals are few, thin, in no preferred direction, and the same from everywhere. */
    void testTrails() {
        constexpr uint32_t SEED = 1337;
        std::mt19937 random(5);
        const auto coordinate = [&random] { return static_cast<float>(random() % 4000000) * 0.01f - 20000.0f; };
        uint32_t bare = 0, warrens = 0, empty = 0;
        bool steady = true, bounded = true;
        std::array<uint32_t, 8> directions = {};
        constexpr uint32_t POINTS = 200000;
        for (uint32_t i = 0; i < POINTS; ++i) {
            const glm::vec2 xz = {coordinate(), coordinate()};
            const calc::TrailPoint at = calc::trail_at(xz, SEED);
            empty += calc::trail_region(xz, SEED) <= 0.0f ? 1 : 0;
            bounded = bounded && std::abs(at.distance) <= calc::TRAIL_EDGE && at.wear >= 0.0f && at.wear <= 1.0f && (at.wear == 0.0f || (at.half_width >= 0.17f && at.half_width <= 0.31f));
            const bool inside = at.wear > 0.2f && std::abs(at.distance) < at.half_width;
            bare += inside ? 1 : 0;
            warrens += calc::warren_at(xz, SEED) > 0.0f ? 1 : 0;
            if (at.wear > 0.2f && std::abs(at.distance) < 2.0f) {
                constexpr float STEP = 0.05f;
                const glm::vec2 slope = glm::vec2(calc::trail_at(xz + glm::vec2(STEP, 0), SEED).distance - at.distance, calc::trail_at(xz + glm::vec2(0, STEP), SEED).distance - at.distance) / STEP;

                // where another path becomes the nearest one it may jump
                if (glm::length(slope) < 3.0f) {
                    const float angle = std::atan2(slope.y, slope.x) / 3.14159265f + 1.0f;
                    ++directions[static_cast<size_t>(angle * 8.0f) % 8];
                    steady = steady && glm::length(slope) > 0.2f;
                }
            }
        }
        const float share = static_cast<float>(bare) / POINTS;
        const auto [least, most] = std::ranges::minmax(directions);
        std::printf("       %.2f %% of the land is trodden, %.2f %% belongs to warrens, %.0f %% has no paths; %u to %u in eight directions\n", 100.0 * share, 100.0 * warrens / POINTS, 100.0 * empty / POINTS, least, most);
        check(bounded && steady, "the distance to a path is bounded and has a slope");
        check(share > 0.0005f && share < 0.015f && empty * 10 > POINTS * 3, "paths cover little of the land and a third of it has none");
        check(most < 2 * least, "paths run in every direction");
    }

    /** The holes lie on dry, level ground in the cells they belong to, and the mesh is a hole. */
    void testBurrows() {
        constexpr uint32_t SEED = 1337;
        uint32_t count = 0;
        bool own = true, dry = true, level = true, known = true;
        for (const glm::vec2 place: {glm::vec2(-76876.0f, -45690.0f), glm::vec2(132214.0f, 64475.0f)}) {
            const glm::ivec2 middle = glm::ivec2(glm::floor(place / static_cast<float>(PLANT_CELL)));
            for (int32_t i = 0; i < 900; ++i) {
                const glm::ivec2 cell = middle + glm::ivec2(i % 30 - 15, i / 30 - 15);
                for (const Plant &burrow: placeBurrows(SEED, cell)) {
                    ++count;
                    own = own && glm::ivec2(glm::floor(glm::dvec2(burrow.position.x, burrow.position.z) / PLANT_CELL)) == cell;
                    known = known && defaultSpecies()[burrow.species].archetype == TreeArchetype::BURROW;
                    const glm::vec2 xz = {static_cast<float>(burrow.position.x), static_cast<float>(burrow.position.z)};
                    const calc::TerrainColumn column = calc::terrain_column(xz, SEED);
                    const float ground = calc::surface_height(column, SEED);
                    dry = dry && ground > 1.5f && (column.water.kind == calc::InlandWater::NONE || ground > column.water.level + 1.0f);
                    for (const glm::vec2 way: {glm::vec2(1, 0), glm::vec2(0, 1)}) level = level && std::abs(calc::surface_height(xz.x + way.x, xz.y + way.y, SEED) - ground) < 0.32f;
                }
            }
        }
        std::printf("       %u holes in %.1f km2\n", count, 2.0 * 900 * PLANT_CELL * PLANT_CELL * 1e-6);
        check(count > 0, "there are burrows");
        check(own && known, "burrows belong to the cell they lie in");
        check(dry && level, "burrows lie on dry and level ground");

        // from the front one looks into the tube, not onto the mound
        const auto &species = defaultSpecies();
        const auto index = static_cast<uint32_t>(std::ranges::find(species, TreeArchetype::BURROW, &TreeSpecies::archetype) - species.begin());
        bool hole = true, small = true, lit = true;
        for (uint32_t variant = 0; variant < mesh::OLD_BURROW; ++variant) {
            const VegetationMesh mesh = generateTree(species[index], SEED, index, variant, 0);
            const mesh::BurrowShape shape = mesh::burrowShape(variant);
            float nearest = 1e9f, up = 0, down = 0;
            for (size_t t = 0; t < mesh.indices.size(); t += 3) {
                const glm::vec3 a = mesh.vertices[mesh.indices[t]].position, b = mesh.vertices[mesh.indices[t + 1]].position, c = mesh.vertices[mesh.indices[t + 2]].position;
                const glm::vec3 from = {0, shape.middle + 0.4f, 1.6f}, way = glm::normalize(glm::vec3(0, shape.middle, 0) - from), e1 = b - a, e2 = c - a, h = glm::cross(way, e2);
                const float det = glm::dot(e1, h);
                if (std::abs(det) > 1e-9f) {
                    const glm::vec3 s = from - a, q = glm::cross(s, e1);
                    const float u = glm::dot(s, h) / det, v = glm::dot(way, q) / det, d = glm::dot(e2, q) / det;
                    if (u >= 0 && v >= 0 && u + v <= 1 && d > 0) nearest = std::min(nearest, d);
                }
            }
            hole = hole && nearest > 1.65f + 0.3f * shape.depth && nearest < 4.0f;

            // the light falls on the earth of the mound from above
            for (size_t t = 0; t < mesh.indices.size(); t += 3) {
                const VegetationVertex &a = mesh.vertices[mesh.indices[t]], &b = mesh.vertices[mesh.indices[t + 1]], &c = mesh.vertices[mesh.indices[t + 2]];
                const glm::vec3 face = glm::cross(b.position - a.position, c.position - a.position);
                const bool top = std::min({a.position.y, b.position.y, c.position.y}) > 0.7f * shape.height;
                (face.y > 0.0f ? up : down) += top ? glm::length(face) : 0.0f;
            }
            lit = lit && up > 4.0f * down;
            std::printf("       variant %u: the hole is %.2f m deep, faces up %.2f, down %.2f\n", variant, nearest - 1.65f, up, down);
            small = small && mesh.triangles() < 1400 && generateTree(species[index], SEED, index, variant, 3).triangles() < 150;
        }
        check(hole, "a burrow is a hole that leads into the earth");
        check(small, "burrows are small meshes");
        check(lit, "the skin of a mound looks outward");
    }

    /** A nest is a small cup whose skin looks outward, and hollow on top. */
    void testNests() {
        constexpr uint32_t SEED = 1337;
        const auto &species = defaultSpecies();
        const auto index = static_cast<uint32_t>(std::ranges::find(species, TreeArchetype::NEST, &TreeSpecies::archetype) - species.begin());
        bool small = true, outward = true, hollow = true, different = true;
        size_t last = 0;
        float lastHeight = 0;
        for (uint32_t variant = 0; variant < 4; ++variant) {
            const VegetationMesh mesh = generateTree(species[index], SEED, index, variant, 0);
            small = small && mesh.triangles() < 1400 && !mesh.castsShadow;
            float out = 0, in = 0, middle = 0, rim = 0;
            for (size_t t = 0; t < mesh.indices.size(); t += 3) {
                const glm::vec3 a = mesh.vertices[mesh.indices[t]].position, b = mesh.vertices[mesh.indices[t + 1]].position, c = mesh.vertices[mesh.indices[t + 2]].position;
                const glm::vec3 face = glm::cross(b - a, c - a), centre = (a + b + c) / 3.0f;

                // the underside
                if (centre.y < 0.03f && std::hypot(centre.x, centre.z) < 0.1f) (face.y < 0.0f ? out : in) += glm::length(face);
                rim = std::max(rim, centre.y);
                if (std::hypot(centre.x, centre.z) < 0.04f) middle = std::max(middle, centre.y);
            }
            outward = outward && out > 3.0f * in;
            hollow = hollow && middle < 0.6f * rim && rim < 0.25f;
            different = different && (variant == 0 || std::abs(rim - lastHeight) > 1e-5f);
            lastHeight = rim;
            last = mesh.triangles();
        }
        std::printf("       a nest has %zu triangles\n", last);
        check(small, "nests are small meshes without a shadow of their own");
        check(outward && hollow, "a nest is a cup");
        check(different, "no two nests are alike");

        // in how many trees, and does each lie on wood
        uint32_t trees = 0, nests = 0, large = 0;
        bool held = true;
        float closest = 1e9f, farthest = 0;
        for (const char *name: {"참나무", "단풍나무", "소나무", "고사목", "야자수"}) {
            const auto kind = static_cast<uint32_t>(std::ranges::find(species, std::string(name), &TreeSpecies::name) - species.begin());
            const VegetationMesh tree = generateTree(species[kind], SEED, kind, 1, 0);
            float height = 0;
            for (const VegetationVertex &v: tree.vertices) height = std::max(height, v.position.y);
            for (uint32_t i = 0; i < 3000; ++i) {
                const auto nest = nestIn(species[kind], tree.form, height, calc::hash_lattice({static_cast<int32_t>(i), 5, 6}, 9u));
                ++trees;
                if (!nest) continue;
                ++nests;
                large += nest->size > 1.5f ? 1 : 0;
                held = held && nest->at.y > 0.2f * height && nest->at.y < 0.95f * height;

                // how close the next wood is, 1: at the wall of the nest
                float nearest = 1e9f;
                for (const VegetationVertex &v: tree.vertices) {
                    if (v.packed >> 30 != static_cast<uint32_t>(VegetationMaterial::BARK)) continue;
                    nearest = std::min(nearest, glm::length((v.position - nest->at - glm::vec3(0, 0.072f * nest->size, 0)) / (nest->size * glm::vec3(0.16f, 0.076f, 0.16f))));
                }
                closest = std::min(closest, nearest);
                farthest = std::max(farthest, nearest);
            }
        }
        std::printf("       %u nests in %u trees, %u of them large, the next wood at %.2f - %.2f of its wall\n", nests, trees, large, closest, farthest);
        check(held && nests > trees / 40 && nests < trees / 10 && large > 0, "some trees carry a nest in a fork");
        check(closest > 0.85f, "no branch runs through a nest");
        check(farthest < 2.0f, "every nest lies on wood");
    }

    /** Few shrubs carry webs; each thread ends in a leaf, and no web hangs in the air. */
    void testWebs() {
        uint32_t frames = 0, lintels = 0;
        bool inside = true, unit = true, tiny = true;
        constexpr uint32_t COUNT = 40000;
        for (uint32_t i = 0; i < COUNT; ++i) {
            const uint32_t dice = calc::hash_lattice({static_cast<int32_t>(i), 3, 4}, 7u);
            const glm::dvec3 foot = {1000.0 + i, 20.0, -500.0};
            const float yaw = 0.01f * static_cast<float>(i % 628);
            if (const auto web = webInFrame(foot, yaw, dice)) {
                ++frames;
                const glm::vec3 way = web->at - foot;
                inside = inside && std::hypot(way.x, way.z) + 0.9f * web->radius < 1.0f && way.y + web->radius < 2.42f && !web->outside;
            }
            if (webUnderLintel(foot, yaw, 1.2f, dice)) ++lintels;
            tiny = tiny && !carriesWeb({.foot = foot, .yaw = yaw, .scale = 1.0f, .stretch = 1.0f, .height = 0.4f, .radius = 0.4f}, dice);
        }

        // in the real shrubs
        const auto &species = defaultSpecies();
        uint32_t shrubs = 0, carry = 0, built = 0, threads = 0, loose = 0, few = 0;
        for (uint32_t index = 0; index < species.size(); ++index) {
            const TreeSpecies &kind = species[index];
            if (kind.seaFloor || kind.rock || kind.archetype != TreeArchetype::SPACE_COLONIZATION || kind.height.y > 4.0f) continue;
            const VegetationMesh mesh = generateTree(kind, 1337, index, 0, 0);
            const NearCards cards(mesh);
            for (uint32_t i = 0; i < 3000; ++i) {
                const uint32_t dice = calc::hash_lattice({static_cast<int32_t>(i), static_cast<int32_t>(index), 4}, 7u);
                const WebShrub shrub = {.foot = {1000.0 + i, 20.0, -500.0}, .yaw = 0.01f * static_cast<float>(i % 628), .scale = 1.0f, .stretch = 0.9f, .height = mesh.height, .radius = mesh.radius};
                ++shrubs;
                if (!carriesWeb(shrub, dice)) continue;
                ++carry;
                const std::optional<Web> web = webInShrub(shrub, cards.all(), dice);
                if (!web) continue;
                ++built;
                const glm::vec3 way = web->at - shrub.foot;
                inside = inside && std::hypot(way.x, way.z) < shrub.radius && way.y - web->radius > 0.05f && way.y + web->radius < 1.02f * shrub.height && web->radius < 0.24f;
                unit = unit && std::abs(glm::length(web->across) - 1.0f) < 1e-3f && std::abs(glm::length(web->up) - 1.0f) < 1e-3f && std::abs(glm::dot(web->across, web->up)) < 0.02f;
                uint32_t held = 0;
                for (const glm::vec2 &end: *web->ends) {
                    if (end == glm::vec2(0)) continue;
                    ++held;
                    const glm::vec3 there = way + web->radius * (end.x * web->across + end.y * web->up);
                    loose += std::ranges::none_of(cards.all(), [&](const NearCards::Card &card) {
                        const float c = std::cos(shrub.yaw), s = std::sin(shrub.yaw);
                        const glm::vec3 leaf = {c * card.centre.x + s * card.centre.z, shrub.stretch * card.centre.y, -s * card.centre.x + c * card.centre.z};
                        return glm::distance(leaf, there) < 0.25f * card.length;
                    }) ? 1 : 0;
                }
                threads += held;
                few += held < 3 || std::ranges::none_of(*web->ends, [](const glm::vec2 &end) { return end.y > 0; }) ? 1 : 0;
            }
        }
        std::printf("       webs in %.1f %% of the shrubs, %.1f %% of the frames, %.1f %% of the lintels; %u of %u places hold one, %.1f threads each\n", 100.0 * carry / shrubs, 100.0 * frames / COUNT,
                    100.0 * lintels / COUNT, built, carry, static_cast<double>(threads) / built);
        check(carry > shrubs / 40 && carry < shrubs / 20 && frames > COUNT / 9 && frames < COUNT / 5, "few shrubs and some frames carry webs");
        check(inside && tiny, "webs hang between what holds them");
        check(loose == 0 && few == 0 && built * 10 > carry * 9, "each thread of a web in a shrub ends in a leaf");
        check(unit, "webs are flat");
    }
} // namespace
