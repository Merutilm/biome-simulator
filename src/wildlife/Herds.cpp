//
// Created by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "Herds.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include "MammalRig.hpp"
#include "WildlifeMath.hpp"
#include "terrain/Climate.hpp"

namespace merutilm::biome {

    namespace {
        constexpr double TWO_PI = 6.283185307179586;

        // m, farther away nobody hears or sees the feet
        constexpr double TREAD_REACH = 90.0;

        /** Direction of a horizontal way as FlyCamera::yaw. */
        float toward(const glm::dvec2 &way) { return static_cast<float>(std::atan2(way.x, way.y)); }

        float heightAt(const glm::dvec2 &at, const uint32_t seed) { return calc::surface_height(static_cast<float>(at.x), static_cast<float>(at.y), seed); }

        /** m/s for scale 1 of its usual way of going: a hare hops. */
        float strolling(const Mammal mammal) { return planOf(mammal).gaits[mammal == Mammal::HARE ? 1 : 0].speed; }
    } // namespace

    float Herds::share() { return std::uniform_real_distribution(0.0f, 1.0f)(random); }

    void Herds::clear() {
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
        herd.pale = herd.mammal == Mammal::HARE ? 1.0f - glm::smoothstep(-6.0f, 1.0f, sample.temperature) : 0.0f;
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t own = calc::hash_lattice({static_cast<int32_t>(i), 5, 9}, dice);
            const double angle = TWO_PI * part(own, 10), distance = habits.spacing + 0.6 * habits.roam * std::sqrt(part(own, 11)) * (count > 1 ? 1.0 : 0.0);
            const glm::dvec2 at = xz + distance * glm::dvec2(std::sin(angle), std::cos(angle));

            // none of them stands in the water
            if (heightAt(at, seed) > 1.0f) {
                const bool young = height > 0.6f && i > 0 && part(own, 12) < 0.2f, male = !young && part(own, 13) < (i == 0 ? 0.8f : 0.3f);
                herd.members.push_back({.at = at,
                                        .yaw = 6.2831853f * part(own, 14),
                                        .head = part(own, 15) < habits.eats ? 1.0f : 0.0f,
                                        .pause = 6.0f * part(own, 16),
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
        return herd;
    }

    void Herds::update(const float dt, const uint32_t seed, const WildlifeSurroundings &around) {
        beasts.clear();
        footfalls.clear();
        cries.clear();
        const glm::dvec2 eye = {around.camera.x, around.camera.z};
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
        const bool person = nearest < habits.flee * seen;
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
            herd.alarm = std::max(herd.alarm, 4.0f + 4.0f * share());
        }
        herd.alarm = std::max(herd.alarm - dt, 0.0f);
        herd.watching = nearest < habits.watch * seen && herd.alarm <= 0.0f;

        // wolves howl at night, stags roar in the twilight
        const bool time = herd.mammal == Mammal::WOLF ? around.sun < 0.0f : herd.mammal != Mammal::DEER || around.sun < 0.35f;
        herd.quiet -= time ? dt : 0.0f;
        if (herd.quiet <= 0.0f) {
            herd.quiet = habits.quiet * (0.6f + 0.8f * share());
            if (herd.alarm <= 0.0f && around.storm < 0.6f) cry(herd, false);
        }
        for (Member &member: herd.members) {
            decide(member, herd, middle, dt, around);
            walk(member, herd, dt, seed, eye);
        }
        show(herd);
    }

    void Herds::decide(Member &member, const Herd &herd, const glm::dvec2 middle, const float dt, const WildlifeSurroundings &around) {
        using enum Habits::Flight;
        const Habits &habits = habitsOf(herd.mammal);
        const glm::dvec2 eye = {around.camera.x, around.camera.z};
        const float stroll = strolling(herd.mammal), own = part(member.dice, 1);
        const float person = wrapped(toward(eye - member.at) - member.yaw);
        member.pause -= dt;
        if (herd.alarm > 0.0f) {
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
        } else if (herd.watching && own < 0.75f) {
            // stands still and stares
            member.wantedSpeed = 0.0f;
            member.wantedHead = 0.0f;
            member.wantedLook = person;
            member.pause = 0.5f + 1.5f * own;
        } else if (member.pause <= 0.0f) {
            const float drawn = share();
            const bool strayed = glm::distance(member.at, middle) > habits.roam;
            member.wantedLook = 0.0f;
            if (drawn < habits.eats && !strayed) {
                member.wantedSpeed = 0.0f;
                member.wantedHead = 1.0f;
                member.pause = 6.0f + 12.0f * share();
            } else if (drawn < habits.eats + habits.looks && !strayed) {
                member.wantedSpeed = 0.0f;
                member.wantedHead = 0.0f;
                member.wantedLook = 1.8f * (share() - 0.5f);
                member.pause = 2.0f + 4.0f * share();
            } else {
                const double angle = TWO_PI * share();
                member.wantedYaw = toward(middle - member.at + 0.8 * habits.roam * glm::dvec2(std::sin(angle), std::cos(angle)));
                member.wantedSpeed = stroll * (0.8f + 0.4f * share());
                member.wantedHead = 0.25f;
                member.pause = 4.0f + 6.0f * share();
            }
        }
        member.head = follow(member.head, member.wantedHead, dt, 0.5f + 0.15f * planOf(herd.mammal).spine.back().at.y);
        member.look = follow(member.look, std::clamp(member.wantedLook, -1.3f, 1.3f), dt, 0.45f);
    }

    void Herds::walk(Member &member, const Herd &herd, const float dt, const uint32_t seed, const glm::dvec2 eye) {
        const Habits &habits = habitsOf(herd.mammal);
        const MammalPlan &plan = planOf(herd.mammal);
        member.speed = follow(member.speed, member.wantedSpeed * member.scale, dt, herd.alarm > 0.0f ? 0.5f : 0.7f);
        const bool halts = member.speed < 0.02f && member.wantedSpeed <= 0.0f && member.walked < 1e8f;
        if (halts) member.speed = 0.0f;
        if (halts && member.walked <= 0.0f) {
            member.height = follow(member.height, member.ground, dt, 0.2f);
            return;
        }

        // no sharper than its length allows
        const float length = (plan.chest.z - plan.pelvis.z + 0.2f) * member.scale;
        const float turn = wrapped(member.wantedYaw - member.yaw), fastest = std::min(member.speed / length, 2.8f) * dt;
        member.yaw = wrapped(member.yaw + std::clamp(turn, -fastest, fastest));
        const glm::dvec2 forward = {std::sin(member.yaw), std::cos(member.yaw)}, before = member.at;
        glm::dvec2 step = forward * static_cast<double>(member.speed * dt);
        for (const Member &other: herd.members) {
            const glm::dvec2 apart = member.at - other.at;
            const double distance = glm::length(apart);
            if (&other != &member && distance < habits.spacing && distance > 1e-6) step += apart / distance * (habits.spacing - distance) * 0.8 * static_cast<double>(dt);
        }
        member.at += step;
        const auto way = static_cast<float>(glm::length(step));
        member.walked += way;
        member.ground += member.slope * static_cast<float>(glm::dot(step, forward));
        const double away = glm::distance(member.at, eye);

        // the last look is at the ground on which it stays
        if (halts || member.walked > (away < 60.0 ? 0.25f : away < 250.0 ? 0.5f : 2.0f)) {
            const bool first = member.walked > 1e8f;
            member.walked = 0.0f;
            const double half = 0.5 * length;
            const float front = heightAt(member.at + forward * half, seed), behind = heightAt(member.at - forward * half, seed);
            const float rise = (front - behind) / length;

            // no way through water and up a cliff: it turns
            if (front < 0.6f || std::abs(rise) > habits.steep) {
                member.at = before;
                member.ground = heightAt(before, seed);
                member.wantedYaw = wrapped(member.yaw + 1.9f);
                member.pause = 1.5f;
            } else {
                // where the feet are, not the bump between them
                member.ground = 0.5f * (front + behind);
                member.slope = first ? rise : glm::mix(member.slope, rise, 0.6f);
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
                                  .luck = 40.0f * part(member.dice, 22),
                                  .scale = member.scale,
                                  .tint = bright * coat.tint * glm::vec3(1.0f + warm, 1.0f, 1.0f - warm),
                                  .pale = herd.pale,
                                  .spotted = coat.spotted || (member.young && herd.mammal == Mammal::DEER)});
            }
        }
    }
} // namespace merutilm::biome
