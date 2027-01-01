//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#include "Herds.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include "MammalRig.hpp"
#include "WildlifeMath.hpp"
#include "terrain/Climate.hpp"
#include "terrain/Trails.hpp"

namespace merutilm::biome {

    namespace {
        constexpr double TWO_PI = 6.283185307179586;

        // m, farther away nobody hears or sees the feet
        constexpr double TREAD_REACH = 90.0;

        // m, nearer ones stand on the ground as it is drawn, and each of their feet for itself
        constexpr double DRAWN_REACH = 60.0;
        constexpr double FEET_REACH = 40.0;

        // m, nearer ones go around stones and trunks, and how far they see them at most
        constexpr double STONES_REACH = 90.0;
        constexpr double STONES_SEEN = 14.0;

        /** Beast::luck */
        float lucky(const uint32_t dice) { return 40.0f * part(dice, 22); }

        /** Direction of a horizontal way as FlyCamera::yaw. */
        float toward(const glm::dvec2 &way) { return static_cast<float>(std::atan2(way.x, way.y)); }

        float heightAt(const glm::dvec2 &at, const uint32_t seed) { return calc::surface_height(static_cast<float>(at.x), static_cast<float>(at.y), seed); }

        /** m/s for scale 1 of its usual way of going: a hare hops. */
        float strolling(const Mammal mammal) { return planOf(mammal).gaits[mammal == Mammal::HARE ? 1 : 0].speed; }

        // m, farther away nobody sees their breath, and degrees C below which it can be seen at all and fully
        constexpr double BREATH_REACH = 30.0;
        constexpr float COLD = 6.0f, FROST = -2.0f;

        // m of water in which nobody grazes
        constexpr float WET = 0.04f;

        // s that one may be busy with drinking
        constexpr float PATIENCE = 70.0f;

        /** The mouth of a standing one that drinks, for scale 1. stretched: as deep as the neck reaches, otherwise at the height of the feet. */
        glm::vec3 mouthDown(const Mammal mammal, const bool stretched) {
            const auto poseAll = [](const float level) {
                std::array<glm::vec3, MAMMALS> all = {};
                for (size_t i = 0; i < MAMMALS; ++i) {
                    const MammalPlan &plan = planOf(static_cast<Mammal>(i));
                    const MammalRig::Pose pose = MammalRig::of(static_cast<Mammal>(i)).pose({.head = 1.0f, .drinks = 1.0f, .water = level});
                    all[i] = pose[static_cast<size_t>(plan.trunk.empty() ? Bone::HEAD : Bone::TRUNK_TIP)](plan.trunk.empty() ? plan.muzzle() : plan.trunk.back());
                }
                return all;
            };
            static const std::array<glm::vec3, MAMMALS> LEVEL = poseAll(0.0f), LOWEST = poseAll(-1.0f);
            return (stretched ? LOWEST : LEVEL)[static_cast<size_t>(mammal)];
        }

        /** m, half as wide as the trunk of a kind for scale 1; the fur gives way a little. */
        float girthOf(const Mammal mammal) {
            static const std::array<float, MAMMALS> GIRTHS = [] {
                std::array<float, MAMMALS> all = {};
                for (size_t i = 0; i < MAMMALS; ++i) all[i] = 0.9f * std::ranges::max(planOf(static_cast<Mammal>(i)).spine, {}, &Flesh::Node::wide).wide;
                return all;
            }();
            return GIRTHS[static_cast<size_t>(mammal)];
        }

        /** m from the edge of the water to where the mouth goes in: a trunk reaches out to the end of the reeds. */
        double reachOut(const Mammal mammal) { return planOf(mammal).trunk.empty() ? 0.10 : 1.20; }
    } // namespace

    MammalRig::State Beast::stateAt(const float time) const {
        return {.phase = phase,
                .speed = speed,
                .head = head,
                .look = look,
                .slope = slope,
                .time = time,
                .luck = luck,
                .flies = flies,
                .alert = alert,
                .drinks = drinks,
                .water = water,
                .breath = breath,
                .effort = effort,
                .floors = floors,
                .turf = turf};
    }

    float Herds::share() { return std::uniform_real_distribution(0.0f, 1.0f)(random); }

    void Herds::clear() {
        puffs.clear();
        land.clear();
        obstacles.clear();
        close.clear();
        wide.clear();
    }

    const Herds::Habits &Herds::habitsOf(const Mammal mammal) {
        using enum Habits::Flight;
        static constexpr std::array<Habits, MAMMALS> HABITS = {{
                // deer, reindeer, antelope, hare
                {0.42f, 3, 8, 2.0f, 18, 48, 24, 11.0f, 0.9f, 0.50f, 0.20f, 75, BOLT},
                {0.36f, 5, 13, 2.2f, 24, 45, 20, 11.0f, 0.8f, 0.50f, 0.12f, 60, BOLT},
                {0.36f, 6, 15, 1.8f, 24, 42, 21, 13.5f, 0.7f, 0.50f, 0.22f, 80, BOLT},
                {0.40f, 1, 3, 1.0f, 10, 16, 8, 12.0f, 1.0f, 0.60f, 0.22f, 1e9f, ZIGZAG},

                // boar, wolf, bear, ibex
                {0.36f, 2, 8, 1.3f, 12, 24, 13, 8.5f, 0.8f, 0.60f, 0.08f, 22, BOLT},
                {0.15f, 2, 6, 1.8f, 22, 50, 24, 9.0f, 0.9f, 0.08f, 0.32f, 70, LEAVE},
                {0.18f, 1, 2, 2.6f, 16, 40, 15, 9.0f, 0.9f, 0.45f, 0.20f, 70, FACE},
                {0.40f, 4, 11, 1.4f, 18, 34, 16, 9.0f, 2.2f, 0.45f, 0.25f, 80, CLIMB},

                // elephant, giraffe, camel
                {0.34f, 4, 9, 4.5f, 30, 65, 24, 5.0f, 0.45f, 0.50f, 0.12f, 45, FACE},
                {0.36f, 2, 7, 4.5f, 40, 75, 30, 5.8f, 0.45f, 0.55f, 0.20f, 1e9f, LEAVE},
                {0.40f, 3, 8, 3.2f, 28, 45, 13, 8.0f, 0.6f, 0.45f, 0.20f, 55, LEAVE},
        }};
        return HABITS[static_cast<size_t>(mammal)];
    }

    const Herds::Stature &Herds::statureOf(const Mammal mammal) {
        static constexpr std::array<Stature, MAMMALS> STATURES = {{
                // deer, reindeer, antelope, hare
                {1.27f, {1.15f, 1.35f}, {1.00f, 1.15f}, {0.70f, 0.90f}},
                {1.11f, {1.10f, 1.30f}, {0.95f, 1.10f}, {0.65f, 0.85f}},
                {0.91f, {0.88f, 0.96f}, {0.80f, 0.88f}, {0.55f, 0.70f}},
                {0.27f, {0.25f, 0.30f}, {0.25f, 0.30f}, {0.20f, 0.24f}},

                // boar, wolf, bear, ibex
                {0.91f, {0.85f, 1.05f}, {0.70f, 0.85f}, {0.38f, 0.55f}},
                {0.78f, {0.78f, 0.88f}, {0.70f, 0.80f}, {0.50f, 0.65f}},
                {1.14f, {1.15f, 1.40f}, {0.95f, 1.10f}, {0.55f, 0.75f}},
                {0.92f, {0.85f, 1.00f}, {0.68f, 0.80f}, {0.45f, 0.60f}},

                // elephant, giraffe (its head is half as high again), camel
                {3.07f, {3.10f, 3.55f}, {2.55f, 2.90f}, {1.95f, 2.35f}},
                {3.13f, {3.35f, 3.70f}, {2.85f, 3.15f}, {2.00f, 2.50f}},
                {1.93f, {1.85f, 2.05f}, {1.75f, 1.90f}, {1.25f, 1.50f}},
        }};
        return STATURES[static_cast<size_t>(mammal)];
    }

    float Herds::scaleOf(const Mammal mammal, const bool male, const bool young, const float luck) {
        const Stature &stature = statureOf(mammal);
        const glm::vec2 height = young ? stature.young : male ? stature.male : stature.female;
        return glm::mix(height.x, height.y, luck) / stature.body;
    }

    std::span<const Herds::Resident> Herds::residentsOf(const Biome biome, const bool far) {
        using enum Mammal;
        static constexpr std::array WOODS = {Resident{DEER, 3}, Resident{BOAR, 4}, Resident{HARE, 2}, Resident{BEAR, 2}, Resident{WOLF, 2}};
        static constexpr std::array MEADOWS = {Resident{DEER, 3}, Resident{HARE, 3}, Resident{BOAR, 2}, Resident{WOLF, 2}};
        static constexpr std::array JUNGLE = {Resident{BOAR, 5}, Resident{DEER, 3}, Resident{BEAR, 2}};
        static constexpr std::array GIANTS = {Resident{DEER, 3}, Resident{BEAR, 4}, Resident{BOAR, 3}, Resident{WOLF, 2}};
        static constexpr std::array NORTH = {Resident{DEER, 3}, Resident{REINDEER, 3}, Resident{BEAR, 3}, Resident{WOLF, 3}, Resident{BOAR, 2}};
        static constexpr std::array TAIGA = {Resident{REINDEER, 4}, Resident{WOLF, 3}, Resident{BEAR, 2}, Resident{HARE, 3}};
        static constexpr std::array TUNDRA = {Resident{REINDEER, 5}, Resident{WOLF, 3}, Resident{HARE, 3}};
        static constexpr std::array SNOWS = {Resident{HARE, 4}, Resident{REINDEER, 3}, Resident{WOLF, 3}};
        static constexpr std::array PLAINS = {Resident{ANTELOPE, 5}, Resident{BOAR, 3}, Resident{HARE, 2}};
        static constexpr std::array MAQUIS = {Resident{HARE, 3}, Resident{BOAR, 3}, Resident{IBEX, 4}};
        static constexpr std::array ROCKS = {Resident{IBEX, 5}, Resident{WOLF, 2}, Resident{HARE, 2}, Resident{BEAR, 1}};
        static constexpr std::array GREAT = {Resident{ELEPHANT, 5}, Resident{GIRAFFE, 5}};
        static constexpr std::array SANDS = {Resident{CAMEL, 1}};
        static constexpr std::array DRY = {Resident{ANTELOPE, 3}, Resident{HARE, 2}};
        static constexpr std::array WANDERERS = {Resident{REINDEER, 1}};
        switch (biome) {
            case Biome::TEMPERATE_FOREST:
            case Biome::BIRCH:
            case Biome::AUTUMN:
            case Biome::GINKGO:
            case Biome::CHERRY:
            case Biome::MOSS_FOREST:
            case Biome::TEMPERATE_RAINFOREST: return far ? std::span<const Resident>() : WOODS;
            case Biome::GRASSLAND:
            case Biome::FLOWER_MEADOW:
            case Biome::LAVENDER:
            case Biome::HEATH:
            case Biome::TERRACE_STEPPE: return far ? std::span<const Resident>() : MEADOWS;
            case Biome::BAMBOO:
            case Biome::RAINFOREST:
            case Biome::CLOUD_FOREST:
            case Biome::SWAMP:
            case Biome::PEAT_BOG:
            case Biome::REEDS: return far ? std::span<const Resident>() : JUNGLE;
            case Biome::REDWOOD: return far ? std::span<const Resident>() : GIANTS;
            case Biome::CONIFEROUS: return far ? std::span<const Resident>() : NORTH;
            case Biome::SNOWY_TAIGA: return far ? std::span<const Resident>() : TAIGA;
            case Biome::TUNDRA:
            case Biome::MOSS_TUNDRA: return far ? std::span<const Resident>(WANDERERS) : TUNDRA;
            case Biome::SNOW:
            case Biome::POLAR_DESERT: return far ? std::span<const Resident>() : SNOWS;
            case Biome::SAVANNA:
            case Biome::RED_SAVANNA:
            case Biome::BAOBAB:
            case Biome::DRY_FOREST: return far ? std::span<const Resident>(GREAT) : PLAINS;
            case Biome::MEDITERRANEAN: return far ? std::span<const Resident>() : MAQUIS;
            case Biome::ALPINE:
            case Biome::KARST:
            case Biome::CANYON:
            case Biome::BADLANDS: return far ? std::span<const Resident>() : ROCKS;
            case Biome::DESERT:
            case Biome::DUNES:
            case Biome::GRAVEL_DESERT:
            case Biome::CACTUS_DESERT:
            case Biome::OASIS: return far ? std::span<const Resident>(SANDS) : DRY;
            default: return {};
        }
    }

    std::vector<Mammal> Herds::livingIn(const Biome biome, const bool far) {
        std::vector<Mammal> found;
        for (const Resident &resident: residentsOf(biome, far)) found.push_back(resident.mammal);
        return found;
    }

    Herds::Herd Herds::born(const glm::ivec2 cell, const bool far, const uint32_t seed) {
        const double edge = far ? FAR_CELL : NEAR_CELL;
        Herd herd = {.cell = cell, .dice = calc::hash_lattice({cell.x, far ? 104 : 101, cell.y}, seed + 940u)};
        const uint32_t dice = herd.dice;
        const float luck = part(dice, 2);

        // no kind is more common: this needs no look at the land
        if (luck > 0.42f) return herd;

        // it likes a rise with a view: there one sees it, too, and not only the grass around it
        glm::dvec2 xz = {};
        float highest = -1e9f;
        for (int32_t i = 0; i < 6; ++i) {
            const glm::dvec2 at = (glm::dvec2(cell) + glm::dvec2(part(dice, 30 + 2 * i), part(dice, 31 + 2 * i))) * edge;
            const float height = heightAt(at, seed);
            if (height > highest) {
                xz = at;
                highest = height;
            }
        }
        const auto x = static_cast<float>(xz.x), z = static_cast<float>(xz.y);
        const calc::TerrainColumn column = calc::terrain_column({x, z}, seed);
        const float ground = calc::surface_height(column, seed);
        if (ground < 3.0f || column.water.kind != calc::InlandWater::NONE) return herd;
        const BiomeSample sample = climate::sample({x, z}, ground, 1.0f, seed);
        const std::span<const Resident> residents = residentsOf(sample.primary, far);
        if (residents.empty()) return herd;
        float sum = 0;
        for (const Resident &resident: residents) sum += resident.weight;

        // cells next to each other draw values far apart: other animals live behind the next hill
        const double turn = 0.7548776662 * cell.x + 0.5698402910 * cell.y + part(seed, far ? 6 : 7);
        float drawn = static_cast<float>(turn - std::floor(turn)) * sum;
        size_t chosen = 0;
        while (chosen + 1 < residents.size() && drawn >= residents[chosen].weight) drawn -= residents[chosen++].weight;
        herd.mammal = residents[chosen].mammal;
        const Habits &habits = habitsOf(herd.mammal);
        const float beside = calc::surface_height(x + 6.0f, z + 6.0f, seed);
        if (luck > habits.density || std::abs(beside - ground) > 8.5f * 0.55f * habits.steep) return herd;

        const float height = planOf(herd.mammal).spine.back().at.y;
        const auto count = habits.least + static_cast<uint32_t>(static_cast<float>(habits.most - habits.least + 1) * 0.999f * part(dice, 3));
        herd.quiet = habits.quiet * (0.2f + 0.8f * part(dice, 5));
        herd.temperature = sample.temperature;
        herd.pale = herd.mammal == Mammal::HARE ? 1.0f - glm::smoothstep(-6.0f, 1.0f, sample.temperature) : 0.0f;
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t own = calc::hash_lattice({static_cast<int32_t>(i), 5, 9}, dice);
            std::optional<glm::dvec2> place;
            for (int32_t k = 0; k < 8 && !place; ++k) {
                const double angle = TWO_PI * part(own, 10 + 30 * k), distance = habits.spacing + 0.6 * habits.roam * std::sqrt(part(own, 11 + 30 * k)) * (count > 1 ? 1.0 : 0.0);
                const glm::dvec2 at = xz + distance * glm::dvec2(std::sin(angle), std::cos(angle));
                if (!crowded(herd, at, habits.spacing, nullptr)) place = at;
            }
            if (!place) continue;

            // none of them stands in the water, nor in a river, a lake or the pools of a swamp; damp ground is no water
            const glm::dvec2 at = *place;
            const Ground here = NearGround::lookAt(at, seed);
            if (here.height > 1.0f && here.water < here.height + 0.05f) {
                const bool young = height > 0.6f && i > 0 && part(own, 12) < 0.2f, male = !young && part(own, 13) < (i == 0 ? 0.8f : 0.3f);
                herd.members.push_back({.at = at,
                                        .yaw = 6.2831853f * part(own, 14),
                                        .head = part(own, 15) < habits.eats ? 1.0f : 0.0f,
                                        .pause = 6.0f * part(own, 16),
                                        .breath = 8.0f * part(own, 18),
                                        .safe = at,
                                        .scale = scaleOf(herd.mammal, male, young, part(own, 17)),
                                        .dice = own,
                                        .male = male,
                                        .young = young});
            }
        }
        for (Member &member: herd.members) {
            member.wantedYaw = member.yaw;
            member.wantedHead = member.head;
        }
        if (!herd.members.empty()) explore(herd, xz, seed);
        return herd;
    }

    std::optional<glm::dvec2> Herds::crowded(const Herd &herd, const glm::dvec2 &at, const double reach, const Member *self) {
        const auto other = std::ranges::find_if(herd.members, [&](const Member &member) { return &member != self && glm::distance(member.at, at) < reach; });
        return other != herd.members.end() ? std::optional(other->at) : std::nullopt;
    }

    void Herds::explore(Herd &herd, const glm::dvec2 &home, const uint32_t seed) {
        const Habits &habits = habitsOf(herd.mammal);
        const auto columnAt = [&](const glm::dvec2 &at) { return calc::terrain_column({static_cast<float>(at.x), static_cast<float>(at.y)}, seed); };
        for (int32_t i = 0; i < 48 && !herd.path; ++i) {
            const double angle = 2.4 * i, distance = habits.roam * std::sqrt((i + 0.5) / 48.0);
            const glm::dvec2 at = home + distance * glm::dvec2(std::sin(angle), std::cos(angle));
            const calc::TrailPoint trail = calc::trail_at({static_cast<float>(at.x), static_cast<float>(at.y)}, seed);
            if (trail.wear > 0.3f) herd.path = at;
        }

        // first come first served
        herd.thirst = 20.0f + 200.0f * part(herd.dice, 8);
        if (!MammalRig::of(herd.mammal).drinksStanding()) return;

        // m that the ground lies above still or slow water, > 0 far away from it
        const auto aboveAt = [&](const glm::dvec2 &at) {
            const calc::TerrainColumn column = columnAt(at);
            const bool good = (column.water.kind == calc::InlandWater::RIVER || column.water.kind == calc::InlandWater::LAKE) && column.water.weight > 0.0f &&
                              glm::length(column.water.flow) < 1.5f;
            return good ? calc::surface_height(column, seed) - column.water.level : 9.0f;
        };

        // the edge of the water between a dry and a wet place
        const auto edgeBetween = [&](glm::dvec2 dry, glm::dvec2 wet) {
            for (int32_t i = 0; i < 7; ++i) {
                const glm::dvec2 middle = 0.5 * (dry + wet);
                (aboveAt(middle) > 0.0f ? dry : wet) = middle;
            }
            return dry;
        };
        std::optional<glm::dvec2> water;
        for (const double distance: {8.0, 16.0, 25.0, 35.0, 45.0}) {
            for (int32_t i = 0; i < 16 && !water; ++i) {
                const double angle = TWO_PI * i / 16.0;
                const glm::dvec2 way = {std::sin(angle), std::cos(angle)}, at = home + distance * way;
                if (aboveAt(at) < -0.05f) water = edgeBetween(at - 10.0 * way, at);
            }
        }
        if (!water) return;

        // more of them beside it, each turned to the water
        const double apart = std::max(1.2, 0.9 * habits.spacing);
        glm::dvec2 along = {};
        for (int32_t i = 0; i < 7; ++i) {
            const int32_t side = i % 2 == 0 ? i / 2 : -(i / 2 + 1);
            const glm::dvec2 guess = *water + along * (apart * side);
            const float level = columnAt(guess).water.level;
            const auto slopeAt = [&](const glm::dvec2 &at) {
                constexpr double STEP = 0.7;
                return glm::dvec2(heightAt(at + glm::dvec2(STEP, 0), seed) - heightAt(at - glm::dvec2(STEP, 0), seed),
                                  heightAt(at + glm::dvec2(0, STEP), seed) - heightAt(at - glm::dvec2(0, STEP), seed)) / (2.0 * STEP);
            };
            const glm::dvec2 rise = slopeAt(guess);
            const double steep = glm::length(rise);
            if (steep < 0.02 || steep > 0.5 * habits.steep) continue;
            const glm::dvec2 up = rise / steep;
            if (i == 0) along = {up.y, -up.x};
            if (aboveAt(guess + 3.0 * up) > 0.0f && aboveAt(guess - 3.0 * up) < 0.0f) {
                const glm::dvec2 edge = edgeBetween(guess + 3.0 * up, guess - 3.0 * up);
                const float reached = columnAt(edge).water.level;
                if (std::abs(reached - level) < 0.1f) {
                    // where the bank is steep one steps closer, until the neck is long enough
                    const double back = mouthDown(herd.mammal, false).z - reachOut(herd.mammal);
                    const float lowest = mouthDown(herd.mammal, true).y;
                    float closer = 0.0f;
                    while (closer < 0.6f && reached - heightAt(edge + (back - closer) * up, seed) < lowest - 0.07f) closer += 0.1f;
                    if (closer < 0.6f) herd.banks.push_back({.edge = edge, .yaw = toward(-up), .level = reached, .closer = closer});
                }
            }
        }
    }

    void Herds::update(const float dt, const uint32_t seed, const WildlifeSurroundings &around) {
        beasts.clear();
        footfalls.clear();
        cries.clear();
        ripples.clear();
        drinkers.clear();
        still = around.speed < 0.3f ? still + dt : 0.0f;
        for (Puff &puff: puffs) puff.age += dt;
        std::erase_if(puffs, [](const Puff &puff) { return puff.age > PUFF_LIFE; });
        const glm::dvec2 eye = {around.camera.x, around.camera.z};
        land.update(seed, around.flood);
        obstacles.update(seed);
        surge = 2.6f * glm::smoothstep(0.4f, 1.0f, around.storm);
        close.settle(eye, [seed](const glm::ivec2 cell) { return born(cell, false, seed); });
        wide.settle(eye, [seed](const glm::ivec2 cell) { return born(cell, true, seed); });
        for (SettledCells<Herd> *cells: {&close, &wide}) {
            for (Herd &herd: cells->getGroups()) {
                if (!herd.members.empty()) live(herd, dt, seed, around);
            }
        }

        // for the next frame
        wolves.clear();
        for (const Beast &beast: beasts) {
            if (beast.mammal == Mammal::WOLF) wolves.emplace_back(beast.at.x, beast.at.z);
        }
    }

    void Herds::cry(const Herd &herd, const bool alarm) {
        const auto index = static_cast<size_t>(share() * 0.999f * static_cast<float>(herd.members.size()));
        const Member &member = herd.members[index];
        const float mouth = planOf(herd.mammal).muzzle().y * member.scale;
        cries.push_back({.at = {member.at.x, member.height + mouth, member.at.y}, .mammal = herd.mammal, .scale = member.scale, .alarm = alarm});
    }

    void Herds::live(Herd &herd, const float dt, const uint32_t seed, const WildlifeSurroundings &around) {
        const Habits &habits = habitsOf(herd.mammal);
        const glm::dvec2 eye = {around.camera.x, around.camera.z};
        glm::dvec2 middle = {};
        double nearest = 1e9;
        for (const Member &member: herd.members) {
            middle += member.at / static_cast<double>(herd.members.size());
            nearest = std::min(nearest, glm::distance(member.at, eye) + 0.5 * std::abs(around.camera.y - member.height));
        }

        // someone who sneaks up gets closer than someone who runs
        const float seen = glm::mix(0.4f, 1.0f, glm::smoothstep(1.5f, 7.0f, around.speed));
        const bool person = around.frightens && nearest < habits.flee * seen;
        const bool prey = planOf(herd.mammal).spine.back().at.y < 2.0f && herd.mammal != Mammal::WOLF && herd.mammal != Mammal::BEAR && herd.mammal != Mammal::CAMEL;
        const auto wolf = std::ranges::find_if(wolves, [&](const glm::dvec2 &at) { return glm::distance(at, middle) < 32.0; });
        const bool hunted = prey && wolf != wolves.end();
        if (person || hunted) {
            if (herd.alarm <= 0.0f) {
                cry(herd, true);
                const float here = heightAt(middle, seed);
                const glm::dvec2 rise = {heightAt(middle + glm::dvec2(5.0, 0.0), seed) - here, heightAt(middle + glm::dvec2(0.0, 5.0), seed) - here};
                herd.uphill = glm::length(rise) > 0.3 ? glm::normalize(rise) : glm::dvec2(0.0);
            }
            herd.danger = person ? eye : *wolf;
            herd.person = person;
            herd.alarm = std::max(herd.alarm, 4.0f + 4.0f * share());
        }

        // the debug mode was switched on while it ran
        if (herd.person && !around.frightens) herd.alarm = 0.0f;
        herd.alarm = std::max(herd.alarm - dt, 0.0f);

        // after a while they no longer mind one that stands still
        const float used = glm::mix(1.0f, 0.5f, glm::smoothstep(15.0f, 60.0f, still));
        herd.watching = nearest < std::max(habits.watch * used, 1.1f * habits.flee) * seen && herd.alarm <= 0.0f;

        // wolves howl at night, stags roar in the twilight
        const bool time = herd.mammal == Mammal::WOLF ? around.sun < 0.0f : herd.mammal != Mammal::DEER || around.sun < 0.35f;
        herd.quiet -= time ? dt : 0.0f;
        if (herd.quiet <= 0.0f) {
            herd.quiet = habits.quiet * (0.6f + 0.8f * share());
            if (herd.alarm <= 0.0f && around.storm < 0.6f) cry(herd, false);
        }

        // by day they go to drink, those that are more careful than the others stay on guard
        herd.thirst -= around.sun > 0.0f ? dt * (0.6f + 0.8f * glm::smoothstep(5.0f, 25.0f, herd.temperature)) : 0.0f;
        if (herd.thirst <= 0.0f && herd.alarm <= 0.0f && !herd.watching) {
            herd.thirst = 120.0f + 180.0f * share();
            uint32_t next = 0;

            // the banks of a flooded river lie below its water
            const bool risen = around.flood.at(glm::vec2(middle)).x > 0.1f;
            for (Member &member: herd.members) {
                if (part(member.dice, 1) >= 0.25f && next < herd.banks.size() && herd.temperature > -3.0f && !risen) {
                    member.errand = Errand::DRINK;
                    member.bank = next++;
                    member.stage = 0;
                    member.busy = 0;
                }
            }
        }
        for (Member &member: herd.members) {
            member.sips = false;
            decide(member, herd, middle, dt, seed, around);
            ring(member, herd, dt, glm::distance(member.at, eye));
            walk(member, herd, dt, seed, eye);
            stand(member, herd.mammal, dt, glm::distance(member.at, eye));
            breathe(member, herd, dt, glm::distance(member.at, eye));
        }
        show(herd);
    }

    void Herds::decide(Member &member, const Herd &herd, const glm::dvec2 middle, const float dt, const uint32_t seed,
                       const WildlifeSurroundings &around) {
        using enum Habits::Flight;
        const Habits &habits = habitsOf(herd.mammal);
        const glm::dvec2 eye = {around.camera.x, around.camera.z};
        const float stroll = strolling(herd.mammal), own = part(member.dice, 1);
        const float person = wrapped(toward(eye - member.at) - member.yaw);
        member.pause -= dt;
        member.detour = std::max(member.detour - dt, 0.0f);
        const float going = member.wantedYaw;
        bool drinking = false;
        if (herd.alarm > 0.0f) {
            member.errand = Errand::NONE;

            // away from the danger, each its own way, but together
            const double distance = glm::distance(member.at, herd.danger);
            const glm::dvec2 away = (member.at - herd.danger + 1e-6) / std::max(distance, 1e-3);
            const glm::dvec2 up = habits.flight == CLIMB ? 0.9 * herd.uphill : glm::dvec2(0.0);
            const bool close = distance < 0.55 * habits.flee;
            const float swerve = habits.flight == ZIGZAG ? 0.85f * (std::sin(5.0f * herd.alarm + 9.0f * own) > 0.0f ? 1.0f : -1.0f) : 0.35f * std::sin(6.0f * own + 0.8f * herd.alarm);
            member.wantedYaw = wrapped(toward(away + up + (middle - member.at) * 0.03) + swerve);
            member.wantedSpeed = habits.run * (0.85f + 0.2f * own);
            if (habits.flight == LEAVE && !close) member.wantedSpeed = std::min(planOf(herd.mammal).gaits[1].speed, 0.45f * habits.run);
            if (habits.flight == FACE && !close) {
                // the large ones first show that they are not afraid
                member.wantedYaw = wrapped(toward(herd.danger - member.at) + 0.3f * (own - 0.5f));
                member.wantedSpeed = std::abs(wrapped(member.wantedYaw - member.yaw)) > 0.5f ? 0.8f * stroll : 0.0f;
            }
            member.wantedHead = 0.0f;
            member.wantedLook = member.wantedSpeed < 0.1f ? person : 0.0f;
            member.pause = 1.0f + 3.0f * share();
        } else if (herd.watching && own < 0.75f && member.deep <= 0.35f * planOf(herd.mammal).pelvis.y * member.scale) {
            // stands still and stares, unless the water rises around it
            member.wantedSpeed = 0.0f;
            member.wantedHead = 0.0f;
            member.wantedLook = person;
            member.pause = 0.5f + 1.5f * own;
        } else if (member.errand == Errand::DRINK) {
            drink(member, herd, dt, around.time);
            drinking = member.stage == 3 && member.wantedHead > 0.5f;
        } else if (member.errand == Errand::TRAIL && member.pause > 0.0f) {
            followPath(member, dt, seed);
        } else if (member.pause <= 0.0f) {
            member.errand = Errand::NONE;
            const float drawn = share();
            const std::optional<glm::dvec2> other = crowded(herd, member.at, 0.6 * habits.spacing, &member);
            const bool strayed = other || glm::distance(member.at, middle) > habits.roam;
            member.wantedLook = 0.0f;
            if (drawn < habits.eats && !strayed && member.deep < WET) {
                member.wantedSpeed = 0.0f;
                member.wantedHead = 1.0f;
                member.pause = 6.0f + 12.0f * share();
            } else if (drawn >= habits.eats && drawn < habits.eats + habits.looks && !strayed) {
                member.wantedSpeed = 0.0f;
                member.wantedHead = 0.0f;
                member.wantedLook = 1.8f * (share() - 0.5f);
                member.pause = 2.0f + 4.0f * share();
            } else {
                const double angle = TWO_PI * share();
                member.wantedYaw = toward(other ? member.at - *other + 1e-3 * glm::dvec2(std::sin(angle), std::cos(angle)) :
                                                  middle - member.at + 0.8 * habits.roam * glm::dvec2(std::sin(angle), std::cos(angle)));
                member.wantedSpeed = stroll * (0.8f + 0.4f * share());
                member.wantedHead = 0.25f;
                member.pause = 4.0f + 6.0f * share();

                // where a path is, they like to walk on it
                if (herd.path && !strayed && share() < 0.5f) {
                    member.wantedYaw = toward(*herd.path - member.at);
                    member.errand = Errand::TRAIL;
                    member.renew = 0.0f;
                    member.pause += static_cast<float>(glm::distance(*herd.path, member.at)) / std::max(member.wantedSpeed * member.scale, 0.1f);
                }
            }
        }

        // around water that is too deep and walls first
        if (member.detour > 0.0f) member.wantedYaw = going;
        member.drinks = follow(member.drinks, drinking ? 1.0f : 0.0f, dt, 0.5f);
        member.head = follow(member.head, member.wantedHead, dt, 0.5f + 0.15f * planOf(herd.mammal).spine.back().at.y);
        member.alert = follow(member.alert, herd.alarm > 0.0f || (herd.watching && own < 0.75f) ? 1.0f : 0.0f, dt, herd.alarm > 0.0f ? 0.1f : 0.35f);
        member.look = follow(member.look, std::clamp(member.wantedLook, -1.3f, 1.3f), dt, 0.45f);
    }

    void Herds::ring(Member &member, const Herd &herd, const float dt, const double away) {
        // m, as in water.frag
        constexpr double RINGS_SEEN = 60.0;

        // it drinks on, or begins anew once the rings of the last time are gone
        if (member.sips && (member.over <= 0.0f || member.over > RINGS_LAST)) {
            member.since = member.over > 0.0f ? dt : member.since + dt;
            member.over = 0.0f;
        } else {
            member.over += dt;
        }
        if (member.over > RINGS_LAST || away > RINGS_SEEN || member.bank >= herd.banks.size()) return;
        const Bank &bank = herd.banks[member.bank];
        const glm::dvec2 forward = {std::sin(bank.yaw), std::cos(bank.yaw)};
        drinkers.push_back({.at = bank.edge + (reachOut(herd.mammal) + bank.closer) * forward,
                            .level = bank.level,
                            .strength = std::min(0.15f * member.scale, 0.3f),
                            .since = member.since,
                            .over = member.over,
                            .dice = part(member.dice, 26)});
    }

    void Herds::drink(Member &member, const Herd &herd, const float dt, const float time) {
        const Bank &bank = herd.banks[member.bank];
        const glm::dvec2 forward = {std::sin(bank.yaw), std::cos(bank.yaw)};

        // the mouth goes down so far in front of its middle
        const glm::dvec2 place = bank.edge - forward * (mouthDown(herd.mammal, false).z * member.scale - reachOut(herd.mammal) - bank.closer);
        const glm::dvec2 rest = place - member.at;
        const double before = glm::dot(rest, forward), aside = glm::length(rest - before * forward);
        const float stroll = strolling(herd.mammal);
        member.busy += dt;
        member.pause = 0.0f;
        member.wantedLook = 0.0f;
        if (member.busy > PATIENCE) {
            member.errand = Errand::NONE;
            return;
        }
        if (member.stage < 2) {
            // to a point a few metres behind the place, then straight on
            const double lead = member.stage == 0 ? 2.5 + 1.5 * member.scale : std::min(0.6 * aside, 1.5);
            const glm::dvec2 aim = place - lead * forward - member.at;
            member.wantedHead = 0.25f;
            member.wantedYaw = member.stage == 0 ? toward(aim) : wrapped(bank.yaw + std::clamp(static_cast<float>(glm::dot(rest, glm::dvec2(forward.y, -forward.x))), -0.8f, 0.8f));
            member.wantedSpeed = stroll * (member.stage == 0 ? 1.0f : std::clamp(static_cast<float>(before), 0.35f, 0.8f));
            if (member.stage == 0 && glm::length(aim) < 0.8 + 0.5 * member.scale) member.stage = 1;
            if (member.stage == 1 && before < 0.12) member.stage = 2;
            member.renew = 1.5f;
            return;
        }
        member.wantedSpeed = 0.0f;
        member.renew -= dt;
        if (member.stage == 2) {
            // looks around before it lowers its head
            member.wantedHead = 0.0f;
            if (member.renew <= 0.0f) {
                member.stage = 3;
                member.renew = 14.0f + 10.0f * part(member.dice, 19);
            }
            return;
        }

        // now and then the head comes up
        const float often = std::fmod(member.renew, 9.0f);
        member.wantedHead = often < 1.8f && member.renew > 4.0f ? 0.0f : 1.0f;
        if (member.renew <= 0.0f || std::abs(before) > 0.6 || aside > 0.8) {
            member.errand = Errand::NONE;
            return;
        }

        // no rings while a trunk is at the mouth
        const bool lifted = !planOf(herd.mammal).trunk.empty() && MammalRig::trunkLifted(member.head, member.drinks, time, lucky(member.dice)) > 0.15f;
        member.sips = member.wantedHead > 0.5f && member.head > 0.95f && !lifted;
        if (member.sips && std::floor(member.renew / 0.7f) != std::floor((member.renew + dt) / 0.7f)) {
            ripples.push_back({.at = bank.edge + (reachOut(herd.mammal) + bank.closer) * forward, .level = bank.level, .strength = std::min(0.15f * member.scale, 0.3f)});
        }
    }

    void Herds::followPath(Member &member, const float dt, const uint32_t seed) {
        member.renew -= dt;
        if (member.renew > 0.0f) return;
        member.renew = 0.5f;
        const auto trailAt = [&](const double x, const double z) { return calc::trail_at({static_cast<float>(member.at.x + x), static_cast<float>(member.at.y + z)}, seed); };
        constexpr double STEP = 0.6;
        const calc::TrailPoint here = trailAt(0, 0);
        if (std::abs(here.distance) > 3.0f || here.wear <= 0.05f) return;
        const glm::dvec2 across = {trailAt(STEP, 0).distance - trailAt(-STEP, 0).distance, trailAt(0, STEP).distance - trailAt(0, -STEP).distance};

        // where two paths meet the distance jumps
        if (glm::length(across) < 0.3 || glm::length(across) > 3.0) return;
        const glm::dvec2 out = glm::normalize(across), heading = {std::sin(member.yaw), std::cos(member.yaw)};
        glm::dvec2 along = {out.y, -out.x};
        if (glm::dot(along, heading) < 0.0) along = -along;
        member.wantedYaw = toward(along - out * std::clamp(0.5 * here.distance, -0.8, 0.8));
    }

    void Herds::breathe(Member &member, const Herd &herd, const float dt, const double away) {
        const MammalPlan &plan = planOf(herd.mammal);
        const float runs = std::clamp(member.speed / (member.scale * plan.gaits.back().speed), 0.0f, 1.0f);

        // it still pants for a while after it has stopped
        member.effort = follow(member.effort, runs, dt, runs > member.effort ? 4.0f : 25.0f);
        const float shoulder = statureOf(herd.mammal).body * member.scale;
        const float before = member.breath;
        member.breath += dt * glm::mix(0.27f, 1.1f, member.effort) * std::pow(0.8f / shoulder, 0.25f);
        if (member.breath > 1024.0f) member.breath -= 1024.0f;
        const float cold = glm::smoothstep(COLD, FROST, herd.temperature);
        if (cold <= 0.0f || away > BREATH_REACH || member.drinks > 0.3f) return;

        // three puffs while the chest falls, of a runner six fainter ones: it leaves them behind, and they shall run into each other
        const bool pants = member.effort > 0.4f;
        const float first = pants ? 0.31f : 0.33f, step = pants ? 0.04f : 0.08f;
        const auto passed = [&](const float at) { return std::floor(member.breath - at) != std::floor(before - at); };
        bool blows = false;
        for (uint32_t i = 0; i < (pants ? 6u : 3u); ++i) blows = blows || passed(first + step * static_cast<float>(i));
        if (!blows || puffs.size() >= MAX_PUFFS) return;
        const Beast beast = {.speed = member.speed / member.scale, .phase = member.phase, .head = member.head, .look = member.look, .slope = member.slope, .breath = member.breath};
        const MammalRig::Pose pose = MammalRig::of(herd.mammal).pose(beast.stateAt(0.0f));
        const MammalRig::Move &head = pose[static_cast<size_t>(Bone::HEAD)];
        const glm::vec3 muzzle = head(plan.muzzle()) * member.scale, blown = glm::normalize(head.turn * glm::normalize(plan.muzzle() - plan.poll) + glm::vec3(0, -0.08f, 0));
        const float c = std::cos(member.yaw), s = std::sin(member.yaw);
        const auto turned = [&](const glm::vec3 &v) { return glm::vec3(v.z * s + v.x * c, v.y, v.z * c - v.x * s); };
        const float force = 0.6f + 0.7f * member.effort;

        // down a hill it falls behind without sinking to the hooves
        puffs.push_back({.at = glm::dvec3(member.at.x, member.height, member.at.y) + glm::dvec3(turned(muzzle)),
                         .velocity = force * turned(blown) + member.speed * glm::vec3(s, std::max(member.slope, 0.0f), c),
                         .age = 0.0f,
                         .size = std::clamp(2.3f * plan.head.back().wide * member.scale, 0.04f, 0.24f) * (1.0f + 0.6f * member.effort),
                         .strength = cold * (0.8f + 0.4f * member.effort) * (pants ? 0.5f : 1.0f),
                         .dice = share()});
    }

    void Herds::walk(Member &member, const Herd &herd, const float dt, const uint32_t seed, const glm::dvec2 eye) {
        const Habits &habits = habitsOf(herd.mammal);
        const MammalPlan &plan = planOf(herd.mammal);
        member.speed = follow(member.speed, member.wantedSpeed * member.scale, dt, herd.alarm > 0.0f ? 0.5f : 0.7f);
        const bool halts = member.speed < 0.02f && member.wantedSpeed <= 0.0f && member.walked < 1e8f;
        if (halts) member.speed = 0.0f;
        const double off = glm::distance(member.at, eye);
        const bool minds = off < STONES_REACH && obstacles.knows(member.at, STONES_SEEN);
        member.clear = member.clear && minds;

        // while the rivers are high one that stands looks at its feet from time to time
        constexpr float PATIENCE = 2.0f;
        member.waited = halts && off < DRAWN_REACH && !land.getFlood().dry() ? member.waited + dt : 0.0f;
        const bool restless = member.waited > PATIENCE;
        if (restless) member.waited = 0.0f;
        if (halts && !restless && member.walked <= 0.0f && (member.drawn || off > DRAWN_REACH) && member.clear == minds) {
            member.height = follow(member.height, member.ground, dt, 0.2f);
            return;
        }

        // no sharper than its length allows; rad/s
        constexpr float TURNING = 2.8f;
        const float length = (plan.chest.z - plan.pelvis.z + 0.2f) * member.scale;
        if (minds) avoid(member, herd, dt);
        else member.bypass = 0.0f;
        const float turn = wrapped(member.wantedYaw + member.bypass - member.yaw), fastest = std::min(member.speed / length, TURNING) * dt;
        member.yaw = wrapped(member.yaw + std::clamp(turn, -fastest, fastest));
        const glm::dvec2 forward = {std::sin(member.yaw), std::cos(member.yaw)}, before = member.at;
        glm::dvec2 step = forward * static_cast<double>(member.speed * dt);
        for (const Member &other: herd.members) {
            const glm::dvec2 apart = member.at - other.at;
            const double distance = glm::length(apart);
            if (&other != &member && distance < habits.spacing && distance > 1e-6) step += apart / distance * (habits.spacing - distance) * 0.8 * static_cast<double>(dt);
        }
        member.at += step;
        if (minds) {
            const glm::dvec2 aside = pushed(member, herd, dt);
            member.at += aside;
            step += aside;
        }
        const auto way = static_cast<float>(glm::length(step));
        member.walked += way;
        member.ground += member.slope * static_cast<float>(glm::dot(step, forward));
        const double away = glm::distance(member.at, eye), half = 0.5 * length;
        const glm::dvec2 ahead = member.at + forward * half, astern = member.at - forward * half;

        // the mesh is looked at in the background: until it is known the animal goes straight on for a while
        const bool near = away < DRAWN_REACH, known = near && static_cast<uint32_t>(land.knows(ahead)) + static_cast<uint32_t>(land.knows(astern)) == 2;
        const bool looks = known || !near ? halts || member.walked > (near ? 0.25f : away < 250.0 ? 0.5f : 2.0f) || known != member.drawn : member.walked > 0.7f;

        // the last look is at the ground on which it stays
        if (looks) {
            const float walked = std::exchange(member.walked, 0.0f);
            const bool first = walked > 1e8f;
            member.drawn = known;
            const auto groundAt = [&](const glm::dvec2 &at) {
                const std::optional<Ground> mesh = known ? land.at(at) : std::nullopt;
                return mesh ? *mesh : NearGround::lookAt(at, seed, land.getFlood());
            };
            const Ground toFront = groundAt(ahead), toBehind = groundAt(astern);
            const float front = toFront.height, behind = toBehind.height;
            const float rise = (front - behind) / length;

            // it wades as far as its legs allow, and always out of the water
            const float deep = toFront.water - front, deepBehind = toBehind.water - behind, wades = 0.35f * plan.pelvis.y * member.scale;
            const bool swims = deep > wades && deep >= deepBehind;

            // one that runs sees the water or the edge of a cliff in time and runs along it
            const float aside = part(member.dice, 24) < 0.5f ? 1.0f : -1.0f;
            const glm::dvec2 soon = member.at + forward * (half + 0.7 * member.speed);
            if (near && member.speed > 3.0f && habits.flight != Habits::Flight::CLIMB && land.knows(soon) && known) {
                const std::optional<Ground> there = land.at(soon);
                if (!there || there->height < 0.6f || there->water - there->height > wades) {
                    member.wantedYaw = wrapped(member.yaw + aside * 0.9f);
                    member.detour = 0.4f;
                }
            }

            // in a storm it goes only up the beach, as far as the waves run
            const bool surf = !halts && front < 0.6f + surge && front < behind - 0.1f;

            // no way through water and up a cliff: it turns
            if (front < 0.6f || surf || swims || std::abs(rise) > habits.steep) {
                // back to where it was, or if that is beyond the edge already, to the last place that was looked at
                const Ground stood = groundAt(before);
                const bool beyond = !first && (stood.height < 0.6f || stood.water - stood.height > wades || stood.height < member.stood - habits.steep * (length + walked)) && member.deep <= wades;
                member.at = beyond ? member.safe : before;

                // its feet may stand on both sides of a notch in the edge of a cliff: not down there
                member.ground = beyond ? member.stood : stood.height;

                // one that flees turns away from the edge at once, a calm one only as far as it has to: else it would walk in circles
                member.wantedYaw = wrapped(member.yaw + aside * (herd.alarm > 0.0f ? 1.9f : 0.5f));
                member.pause = 1.5f;
                member.detour = 1.0f;

                // it turns on the spot, and looks again before its next step: else it would creep on, one step between two looks
                member.speed = std::min(member.speed, TURNING * length);
                member.walked = halts ? 0.0f : std::min(walked, 10.0f);
            } else {
                // where the feet are, not the bump between them
                member.ground = 0.5f * (front + behind);
                member.slope = first ? rise : glm::mix(member.slope, rise, 0.6f);
                member.deep = deep;
                member.safe = member.at;
                member.stood = member.ground;
            }

            // it does not stay where the others have pushed it into the water
            if (std::max(deep, deepBehind) > wades && herd.alarm <= 0.0f && member.errand != Errand::DRINK) {
                if (swims) member.wantedYaw = wrapped(member.yaw + 2.6f);
                member.wantedSpeed = std::max(member.wantedSpeed, strolling(herd.mammal));
                member.wantedHead = 0.0f;
                member.pause = 1.5f;
            }
            if (first) member.height = member.ground;
        }
        member.height = follow(member.height + member.slope * static_cast<float>(glm::dot(step, forward)), member.ground, dt, 0.15f);

        const GaitPlan gait = MammalRig::gaitAt(plan, member.speed / member.scale);
        const float last = member.phase;
        member.phase += member.speed * dt / (gait.stride * member.scale);
        if (away < TREAD_REACH) tread(member, herd.mammal, gait, last);
        if (member.phase > 1024.0f) member.phase -= 1024.0f;
    }

    void Herds::avoid(Member &member, const Herd &herd, const float dt) {
        member.peek -= dt;
        if (member.peek > 0.0f || member.speed <= 0.0f) return;
        const MammalPlan &plan = planOf(herd.mammal);

        // one that turns away from a cliff goes on turning: between the cliff and a stone it would turn to and fro for ever
        if (member.detour > 0.0f && herd.alarm <= 0.0f) {
            member.bypass = 0.0f;
            return;
        }

        // s between two looks, and that it looks ahead
        const bool runs = member.speed > 3.0f;
        member.peek = runs ? 0.08f : 0.2f;
        const float ahead = 1.05f * plan.muzzle().z * member.scale + (runs ? 0.9f : 1.2f) * member.speed;

        // at the bank it has to come close to the stones beside the water
        const bool arrives = member.errand == Errand::DRINK && member.stage > 0;
        const double far = std::min(arrives ? plan.muzzle().z * member.scale + 0.1f : ahead + 0.3f * member.scale, static_cast<float>(STONES_SEEN));
        const float wide = 1.15f * girthOf(herd.mammal) * member.scale + 0.06f, side = member.bypass != 0.0f ? member.bypass : 0.5f - part(member.dice, 24);

        // among dense trees no way is free as far as a runner looks: then the one that is free for the next steps
        const double least = std::min(far, static_cast<double>(1.3f * plan.muzzle().z * member.scale));
        std::optional<float> way;
        for (double reach = far; !way && reach > 0.0; reach = reach > least ? std::max(0.5 * reach, least) : 0.0) way = obstacles.wayAround(member.at, member.wantedYaw, reach, wide, side);
        member.bypass = way ? wrapped(*way - member.wantedYaw) : 0.0f;
    }

    glm::dvec2 Herds::pushed(Member &member, const Herd &herd, const float dt) {
        // s, after which it looks for another way
        constexpr float PATIENT = 0.8f;
        const MammalPlan &plan = planOf(herd.mammal);
        const glm::dvec2 forward = {std::sin(member.yaw), std::cos(member.yaw)};
        const double scale = member.scale;
        const glm::dvec2 out = obstacles.wayOut(member.at + forward * (plan.spine.front().at.z * scale), member.at + forward * (plan.muzzle().z * scale), girthOf(herd.mammal) * member.scale);

        // one that was born in a stone stands beside it from now on
        if (!std::exchange(member.clear, true)) return out;
        const double back = -glm::dot(out, forward), goes = member.speed * dt;
        if (back > 0.3 * goes && goes > 0.0) {
            member.stuck += dt;

            // one that runs turns along the stone, a calm one takes its time
            const float along = glm::dot(out, glm::dvec2(forward.y, -forward.x)) < 0.0 ? -1.0f : 1.0f;
            if (member.speed > 3.0f) member.yaw = wrapped(member.yaw + along * 2.5f * dt);

            // the feet do not run on
            member.speed = std::max(member.speed * (1.0f - 0.5f * std::min(static_cast<float>(back / goes), 1.0f)), std::min(member.speed, 0.4f * strolling(herd.mammal) * member.scale));
        } else {
            member.stuck = std::max(member.stuck - 0.5f * dt, 0.0f);
        }
        member.hemmed = std::max(member.hemmed - 0.02f * dt, 0.0f);
        if (member.stuck > PATIENT) {
            member.stuck = 0.0f;

            // away from this stone, but not against the next one
            const float side = 0.5f - part(member.dice, 24), away = wrapped(toward(out) - 0.9f * side), wide = 1.15f * girthOf(herd.mammal) * member.scale + 0.06f;
            member.wantedYaw = obstacles.wayAround(member.at, away, 2.5 * plan.muzzle().z * scale, wide, side).value_or(away);
            member.detour = 1.0f;
            member.hemmed += 1.0f;
            if (herd.alarm <= 0.0f) {
                member.errand = Errand::NONE;
                member.pause = 2.0f;

                // in a nook between rocks it does not try without end, it grazes there for a while
                if (member.hemmed > 2.0f) {
                    member.wantedSpeed = 0.0f;
                    member.wantedHead = 1.0f;
                    member.detour = 0.0f;
                    member.pause = 10.0f + 15.0f * part(member.dice, 25);
                }
            }
        }
        return out;
    }

    void Herds::stand(Member &member, const Mammal mammal, const float dt, const double away) {
        // s, after which the feet of one that does not walk are where they belong
        constexpr float SETTLED = 0.5f;
        member.rested = away > FEET_REACH || member.speed > 0.0f || member.walked > 0.0f ? 0.0f : member.rested + dt;
        if (away > FEET_REACH) {
            member.floors = {};
            member.turf = 0.0f;
        }
        if (away > FEET_REACH || member.rested > SETTLED) return;
        const MammalRig &rig = MammalRig::of(mammal);
        const std::array<glm::vec2, 4> feet = rig.footing({.phase = member.phase, .speed = member.speed / member.scale});
        const glm::dvec2 forward = {std::sin(member.yaw), std::cos(member.yaw)}, left = {forward.y, -forward.x};
        const float most = 0.22f * planOf(mammal).pelvis.y;
        const auto settle = [&](float &value, const glm::vec2 &place, const float seconds) {
            const glm::dvec2 from = glm::dvec2(place) * static_cast<double>(member.scale), at = member.at + left * from.x + forward * from.y;
            if (!land.knows(at)) {
                member.rested = 0.0f;
            } else {
                // no smooth ground at a wall
                const std::optional<Ground> mesh = land.at(at);
                const float above = mesh ? (mesh->height - member.height - member.slope * static_cast<float>(from.y)) / member.scale : 0.0f;
                value = follow(value, std::clamp(above, -most, most), dt, seconds);
            }
        };
        for (size_t leg = 0; leg < feet.size(); ++leg) settle(member.floors[leg], feet[leg], 0.05f);
        settle(member.turf, {0.0f, rig.mouthAt(member.slope)}, 0.12f);
    }

    void Herds::tread(const Member &member, const Mammal mammal, const GaitPlan &gait, const float before) {
        const MammalPlan &plan = planOf(mammal);
        const glm::dvec2 forward = {std::sin(member.yaw), std::cos(member.yaw)}, left = {forward.y, -forward.x};
        for (size_t leg = 0; leg < gait.starts.size(); ++leg) {
            if (std::floor(member.phase - gait.starts[leg]) != std::floor(before - gait.starts[leg])) {
                const glm::vec2 landing = MammalRig::landing(plan, gait, leg) * member.scale;
                footfalls.push_back({.at = member.at + left * static_cast<double>(landing.x) + forward * static_cast<double>(landing.y),
                                     .yaw = member.yaw,
                                     .mammal = mammal,
                                     .scale = member.scale,
                                     .hind = leg >= 2,
                                     .force = std::clamp(member.speed / (member.scale * plan.gaits.back().speed), 0.0f, 1.0f)});
            }
        }
    }

    Herds::Coat Herds::coatOf(const Mammal mammal, const uint32_t dice) {
        // the coat of the plan, and two rarer ones
        using Breeds = std::array<Coat, 3>;
        static constexpr std::array<Breeds, MAMMALS> BREEDS = {{
                // deer: red, axis with spots, grey; reindeer: brown, nearly white, dark
                {{{{1.0f, 1.0f, 1.0f}}, {{1.55f, 1.55f, 1.25f}, true}, {{0.62f, 0.90f, 1.45f}}}},
                {{{{1.0f, 1.0f, 1.0f}}, {{2.6f, 3.2f, 3.9f}}, {{0.50f, 0.50f, 0.52f}}}},

                // antelope: fawn, dark, pale; hare: brown, grey, sandy
                {{{{1.0f, 1.0f, 1.0f}}, {{0.45f, 0.48f, 0.60f}}, {{1.45f, 2.1f, 2.6f}}}},
                {{{{1.0f, 1.0f, 1.0f}}, {{0.62f, 0.85f, 1.40f}}, {{1.55f, 1.55f, 1.35f}}}},

                // boar: black, rusty, grey; wolf: grey, black, white
                {{{{1.35f, 1.35f, 1.4f}}, {{3.4f, 2.2f, 1.4f}}, {{2.2f, 2.5f, 2.9f}}}},
                {{{{1.0f, 1.0f, 1.0f}}, {{0.40f, 0.42f, 0.47f}}, {{3.6f, 4.0f, 4.6f}}}},

                // bear: brown, black, blond; ibex: brown, sandy, dark
                {{{{1.0f, 1.0f, 1.0f}}, {{0.45f, 0.72f, 1.25f}}, {{3.3f, 3.6f, 3.4f}}}},
                {{{{1.0f, 1.0f, 1.0f}}, {{2.0f, 1.9f, 1.7f}}, {{0.50f, 0.50f, 0.52f}}}},

                // elephant: grey, red with dust, dark; giraffe; camel: tawny, dark brown, nearly white
                {{{{1.0f, 1.0f, 1.0f}}, {{1.75f, 1.15f, 0.80f}}, {{0.62f, 0.62f, 0.64f}}}},
                {{{{1.0f, 1.0f, 1.0f}}, {{0.75f, 0.70f, 0.65f}}, {{1.25f, 1.30f, 1.35f}}}},
                {{{{1.0f, 1.0f, 1.0f}}, {{0.32f, 0.30f, 0.30f}}, {{1.8f, 2.3f, 3.1f}}}},
        }};
        const float drawn = part(dice, 23);
        return BREEDS[static_cast<size_t>(mammal)][drawn < 0.44f ? 0 : (drawn < 0.74f ? 1 : 2)];
    }

    void Herds::show(const Herd &herd) {
        // the bears and the wolves of one family may differ, a herd is of one breed
        const bool mixed = herd.mammal == Mammal::WOLF || herd.mammal == Mammal::BEAR;
        for (const Member &member: herd.members) {
            if (beasts.size() < MAX_BEASTS) {
                const Coat coat = coatOf(herd.mammal, mixed ? member.dice : herd.dice);
                const float bright = 0.76f + 0.48f * part(member.dice, 20), warm = 0.16f * (part(member.dice, 21) - 0.5f);
                beasts.push_back({.mammal = herd.mammal,
                                  .male = member.male,
                                  .at = {member.at.x, member.height, member.at.y},
                                  .velocity = member.speed * glm::vec3(std::sin(member.yaw), member.slope, std::cos(member.yaw)),
                                  .yaw = member.yaw,
                                  .speed = member.speed / member.scale,
                                  .phase = member.phase,
                                  .head = member.head,
                                  .look = member.look,
                                  .slope = member.slope,
                                  .luck = lucky(member.dice),
                                  .flies = glm::smoothstep(8.0f, 20.0f, herd.temperature),
                                  .alert = member.alert,
                                  .drinks = member.drinks,
                                  .water = member.drinks > 0.0f && member.bank < herd.banks.size() ? (herd.banks[member.bank].level - member.height) / member.scale : 0.0f,
                                  .breath = member.breath,
                                  .effort = member.effort,
                                  .floors = member.floors,
                                  .turf = member.turf,
                                  .scale = member.scale,
                                  .tint = bright * coat.tint * glm::vec3(1.0f + warm, 1.0f, 1.0f - warm),
                                  .pale = herd.pale,
                                  .spotted = coat.spotted || (member.young && herd.mammal == Mammal::DEER)});
            }
        }
    }
} // namespace merutilm::biome
