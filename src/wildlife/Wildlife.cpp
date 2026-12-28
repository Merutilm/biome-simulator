//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
//

#include "Wildlife.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <ranges>
#include "terrain/Climate.hpp"

namespace merutilm::biome {

    namespace {
        constexpr double TWO_PI = 6.283185307179586;

        // m, edge of the cells: deer, birds, fish
        constexpr std::array<float, 3> CELL = {62.0f, 95.0f, 34.0f};
        constexpr std::array<float, 3> REACH = {Wildlife::DEER_REACH, Wildlife::BIRD_REACH, Wildlife::FISH_REACH};

        /** The k-th random share (0 .. 1) of a group. */
        float part(const uint32_t dice, const int k) {
            return calc::dice_share(calc::hash_lattice({k, 17, 3}, dice), 8u, 1023u);
        }

        /** Smooth wandering between -1 and 1 with a rhythm of its own for each key. */
        double wander(const double time, const uint32_t dice, const int key) {
            const double a = part(dice, key), b = part(dice, key + 1), c = part(dice, key + 2);
            return 0.6 * std::sin(time * (0.35 + 0.5 * a) + TWO_PI * b) + 0.4 * std::sin(time * (0.9 + 0.8 * c) + TWO_PI * a);
        }

        float wrapped(const float angle) { return angle - 6.2831853f * std::floor(angle / 6.2831853f + 0.5f); }

        /** Direction of a movement as FlyCamera::yaw. */
        float yawOf(const glm::vec3 &v) { return std::atan2(v.x, v.z); }

        float follow(const float value, const float target, const float dt, const float seconds) {
            return value + (target - value) * (1.0f - std::exp(-dt / seconds));
        }
    } // namespace

    float Wildlife::share() { return std::uniform_real_distribution(0.0f, 1.0f)(random); }

    void Wildlife::update(const float dt, const double time, const uint32_t worldSeed, const WildlifeSurroundings &around) {
        if (worldSeed != seed) {
            // of the old world
            for (std::future<Group> &birth: births) {
                if (birth.valid()) birth.wait();
                birth = {};
            }
            groups.clear();
            seed = worldSeed;
        }
        animals.clear();
        prints.clear();
        bark.reset();
        for (const AnimalKind kind: {AnimalKind::DEER, AnimalKind::BIRD, AnimalKind::FISH}) {
            settle(kind, around.camera);
            for (Group &group: groups) {
                if (group.kind == kind && group.species != Species::NONE) {
                    switch (kind) {
                        case AnimalKind::DEER:
                            graze(group, dt, around);
                            addDeer(group);
                            break;
                        case AnimalKind::BIRD: addBirds(group, dt, time, around); break;
                        case AnimalKind::FISH: addFish(group, time, around); break;
                    }
                }
            }
        }
    }

    void Wildlife::settle(const AnimalKind kind, const glm::dvec3 &camera) {
        const auto k = static_cast<size_t>(kind);
        const double edge = CELL[k], reach = REACH[k];
        const glm::dvec2 eye = {camera.x, camera.z};
        const auto away = [&](const glm::ivec2 cell) { return glm::distance((glm::dvec2(cell) + 0.5) * edge, eye); };
        std::erase_if(groups, [&](const Group &group) { return group.kind == kind && away(group.cell) > 1.25 * reach + edge; });

        std::future<Group> &birth = births[k];
        if (birth.valid() && birth.wait_for(std::chrono::seconds(0)) == std::future_status::ready) groups.push_back(birth.get());
        if (birth.valid()) return;

        // the nearest cell that is not known yet
        const auto rings = static_cast<int>(std::ceil(reach / edge));
        const glm::ivec2 middle = glm::ivec2(glm::floor(eye / edge));
        std::optional<glm::ivec2> next;
        for (int i = 0; i < (2 * rings + 1) * (2 * rings + 1); ++i) {
            const glm::ivec2 cell = middle + glm::ivec2(i % (2 * rings + 1), i / (2 * rings + 1)) - rings;
            const bool nearer = away(cell) < reach && (!next || away(cell) < away(*next));
            if (nearer && std::ranges::none_of(groups, [&](const Group &group) { return group.kind == kind && group.cell == cell; })) next = cell;
        }
        if (next) birth = std::async(std::launch::async, born, kind, *next, seed);
    }

    Wildlife::Group Wildlife::born(const AnimalKind kind, const glm::ivec2 cell, const uint32_t seed) {
        const auto k = static_cast<uint32_t>(kind);
        Group group = {.cell = cell, .kind = kind, .dice = calc::hash_lattice({cell.x, 101 + static_cast<int>(k), cell.y}, seed + 940u)};
        const uint32_t dice = group.dice;
        glm::dvec2 xz = (glm::dvec2(cell) + 0.2 + 0.6 * glm::dvec2(part(dice, 0), part(dice, 1))) * static_cast<double>(CELL[k]);
        const float luck = part(dice, 2);

        // most cells are empty: these need no look at the land
        constexpr std::array<float, 3> CHANCE = {0.65f, 0.6f, 0.85f};
        if (luck > CHANCE[k]) return group;
        if (kind == AnimalKind::DEER) {
            // a herd likes a rise with a view: there one sees it, too, and not only the grass around it
            const auto heightAt = [&](const glm::dvec2 at) { return calc::surface_height(static_cast<float>(at.x), static_cast<float>(at.y), seed); };
            float highest = heightAt(xz);
            for (int i = 0; i < 6; ++i) {
                const glm::dvec2 other = (glm::dvec2(cell) + glm::dvec2(part(dice, 30 + 2 * i), part(dice, 31 + 2 * i))) * static_cast<double>(CELL[k]);
                const float height = heightAt(other);
                if (height > highest) xz = other;
                highest = std::max(highest, height);
            }
        }
        const auto x = static_cast<float>(xz.x), z = static_cast<float>(xz.y);
        const calc::TerrainColumn column = calc::terrain_column({x, z}, seed);
        const float ground = calc::surface_height(column, seed);
        group.home = {xz.x, ground, xz.y};
        const BiomeSample sample = climate::sample({x, z}, ground, 1.0f, seed);
        if (kind == AnimalKind::FISH) {
            if (ground > -3.0f || sample.temperature < -4.0f) return group;
            group.species = sample.temperature > 19.0f && ground > -45.0f ? Species::REEF_FISH : Species::SEA_FISH;
            group.count = 14 + static_cast<uint32_t>(40.0f * part(dice, 3) * part(dice, 3));

            // the bed rises somewhere on their round: over its highest place they still have to fit
            float bed = ground;
            for (int i = 0; i < 8; ++i) {
                const float a = 0.785398f * static_cast<float>(i), around = i % 2 == 0 ? 12.0f : 7.0f;
                bed = std::max(bed, calc::surface_height(x + around * std::sin(a), z + around * std::cos(a), seed));
            }
            if (bed > -3.5f) {
                group.species = Species::NONE;
                return group;
            }

            // m above the bed, at least 1.5 below the waves
            const double room = std::max(-static_cast<double>(bed) - 3.0, 0.5);
            group.home.y = bed + 1.5 + (std::min(room, 14.0) - 0.5) * part(dice, 4);
            return group;
        }
        if (kind == AnimalKind::BIRD) {
            const bool coast = ground < 12.0f && ground > -60.0f &&
                               calc::surface_height(x + 250.0f, z, seed) * calc::surface_height(x - 250.0f, z, seed) < 0.0f;
            if (sample.temperature < -14.0f || (ground < -5.0f && !coast)) return group;
            const float drawn = part(dice, 3);
            if (coast || ground < 0.0f) {
                group.species = Species::GULL;
                group.count = 5 + static_cast<uint32_t>(9.0f * part(dice, 5));
            } else if (drawn < 0.12f) {
                group.species = Species::EAGLE;
                group.count = 1 + static_cast<uint32_t>(1.6f * part(dice, 5));
            } else if (drawn < 0.28f) {
                group.species = Species::GOOSE;
                group.count = 7 + static_cast<uint32_t>(12.0f * part(dice, 5));
            } else {
                group.species = Species::SONGBIRD;

                // many small ones or a few as large as crows
                group.count = 5 + static_cast<uint32_t>((40.0f - 30.0f * part(dice, 23)) * part(dice, 5));
            }

            // above every hill along the loop
            const float loop = group.species == Species::GOOSE ? 380.0f : group.species == Species::SONGBIRD ? 62.0f : 110.0f;
            float highest = std::max(ground, 0.0f);
            for (int i = 0; i < 8; ++i) {
                const auto a = static_cast<float>(TWO_PI * i / 8.0);
                highest = std::max(highest, calc::surface_height(x + loop * std::sin(a), z + loop * std::cos(a), seed));
            }
            const float lowest = group.species == Species::GOOSE ? 55.0f : group.species == Species::EAGLE ? 45.0f : group.species == Species::GULL ? 17.0f : 12.0f;
            group.home.y = highest + lowest + (group.species == Species::SONGBIRD ? 12.0f : 45.0f) * part(dice, 6);
            return group;
        }

        const bool wet = column.water.kind != calc::InlandWater::NONE;
        const float beside = calc::surface_height(x + 6.0f, z + 6.0f, seed);
        if (ground < 3.0f || wet || std::abs(beside - ground) > 4.0f || sample.temperature < -20.0f) return group;
        switch (sample.primary) {
            case Biome::TEMPERATE_FOREST:
            case Biome::GRASSLAND:
            case Biome::BIRCH:
            case Biome::AUTUMN:
            case Biome::FLOWER_MEADOW:
            case Biome::MOSS_FOREST:
            case Biome::CHERRY:
            case Biome::HEATH:
            case Biome::LAVENDER:
            case Biome::GINKGO:
            case Biome::BAMBOO:
            case Biome::RAINFOREST:
            case Biome::CLOUD_FOREST:
            case Biome::SWAMP:
            case Biome::REDWOOD:
            case Biome::TERRACE_STEPPE:
            case Biome::TEMPERATE_RAINFOREST: group.species = Species::DEER; break;
            case Biome::TUNDRA:
            case Biome::MOSS_TUNDRA:
            case Biome::CONIFEROUS:
            case Biome::SNOWY_TAIGA:
            case Biome::SNOW: group.species = Species::REINDEER; break;
            case Biome::SAVANNA:
            case Biome::RED_SAVANNA:
            case Biome::BAOBAB:
            case Biome::DESERT:
            case Biome::CACTUS_DESERT:
            case Biome::MEDITERRANEAN:
            case Biome::ALPINE:
            case Biome::KARST:
            case Biome::DRY_FOREST: group.species = Species::ANTELOPE; break;
            default: return group;
        }
        group.count = 3 + static_cast<uint32_t>(6.0f * part(dice, 3));
        for (uint32_t i = 0; i < group.count; ++i) {
            const int key = 20 + 5 * static_cast<int>(i);
            const double angle = TWO_PI * part(dice, key), distance = 3.0 + 13.0 * part(dice, key + 1);
            const glm::dvec2 at = xz + distance * glm::dvec2(std::sin(angle), std::cos(angle));

            // none of them stands in the water
            const float below = calc::surface_height(static_cast<float>(at.x), static_cast<float>(at.y), seed);
            const bool dry = below > 1.0f;
            if (dry) group.herd.push_back({.at = at,
                                  .yaw = 6.2831853f * part(dice, key + 2),
                                  .head = part(dice, key + 3) < 0.6f ? 1.0f : 0.0f,
                                  .pause = 4.0f * part(dice, key + 4),
                                  .dice = calc::hash_lattice({static_cast<int>(i), 5, 9}, dice)});
        }
        for (Deer &deer: group.herd) {
            deer.wantedYaw = deer.yaw;
            deer.wantedHead = deer.head;
        }
        return group;
    }

    void Wildlife::graze(Group &group, const float dt, const WildlifeSurroundings &around) {
        glm::dvec2 middle = {};
        double nearest = 1e9;
        const glm::dvec2 eye = {around.camera.x, around.camera.z};
        for (const Deer &deer: group.herd) {
            middle += deer.at / static_cast<double>(group.herd.size());
            nearest = std::min(nearest, glm::distance(deer.at, eye) + 0.5 * std::abs(around.camera.y - deer.ground));
        }

        // someone who sneaks up gets closer than someone who runs
        const float shy = glm::mix(5.0f, 24.0f, glm::smoothstep(4.0f, 45.0f, around.speed));
        if (nearest < shy && group.alarm <= 0.0f && !group.herd.empty()) bark = group.herd.front().at;
        if (nearest < shy) group.alarm = std::max(group.alarm, 4.0f + 4.0f * share());
        group.alarm = std::max(group.alarm - dt, 0.0f);
        for (Deer &deer: group.herd) walk(deer, group, middle, dt, around);
    }

    void Wildlife::walk(Deer &deer, const Group &group, const glm::dvec2 middle, const float dt, const WildlifeSurroundings &around) {
        const glm::dvec2 eye = {around.camera.x, around.camera.z};
        const auto toward = [](const glm::dvec2 way) { return static_cast<float>(std::atan2(way.x, way.y)); };
        deer.pause -= dt;
        if (group.alarm > 0.0f) {
            // away from the danger, each its own way, but together
            const glm::dvec2 away = glm::normalize(deer.at - eye + 1e-6);
            const glm::dvec2 together = (middle - deer.at) * 0.03;
            deer.wantedYaw = toward(away + together) + 0.35f * std::sin(static_cast<float>(deer.dice % 100u) + 0.8f * group.alarm);
            deer.wantedSpeed = 9.5f + 2.5f * part(deer.dice, 1);
            deer.wantedHead = 0.0f;
            deer.pause = 1.0f + 3.0f * share();
        } else if (deer.pause <= 0.0f) {
            const float drawn = share();
            const bool strayed = glm::distance(deer.at, middle) > 18.0;
            if (drawn < 0.45f && !strayed) {
                // eats
                deer.wantedSpeed = 0.0f;
                deer.wantedHead = 1.0f;
                deer.pause = 6.0f + 12.0f * share();
            } else if (drawn < 0.65f && !strayed) {
                // looks around
                deer.wantedSpeed = 0.0f;
                deer.wantedHead = 0.0f;
                deer.pause = 2.0f + 4.0f * share();
            } else {
                const double angle = TWO_PI * share();
                deer.wantedYaw = toward(middle - deer.at + 14.0 * glm::dvec2(std::sin(angle), std::cos(angle)));
                deer.wantedSpeed = 0.8f + 0.7f * share();
                deer.wantedHead = 0.25f;
                deer.pause = 4.0f + 6.0f * share();
            }
        }
        deer.head = follow(deer.head, deer.wantedHead, dt, 0.6f);
        deer.speed = follow(deer.speed, deer.wantedSpeed, dt, group.alarm > 0.0f ? 0.5f : 0.8f);
        if (deer.speed < 0.02f && deer.walked < 1.0f) {
            deer.speed = 0.0f;
            return;
        }

        // no sharper than its speed allows
        const float turn = wrapped(deer.wantedYaw - deer.yaw), fastest = (deer.speed > 4.0f ? 2.6f : 1.4f) * dt;
        deer.yaw = wrapped(deer.yaw + std::clamp(turn, -fastest, fastest));
        const glm::dvec2 forward = {std::sin(deer.yaw), std::cos(deer.yaw)};
        const glm::dvec2 before = deer.at;
        glm::dvec2 step = forward * static_cast<double>(deer.speed * dt);
        for (const Deer &other: group.herd) {
            const glm::dvec2 apart = deer.at - other.at;
            const double distance = glm::length(apart);
            if (&other != &deer && distance < 1.7 && distance > 1e-6) step += apart / distance * (1.7 - distance) * 0.8 * static_cast<double>(dt);
        }
        deer.at += step;
        deer.walked += static_cast<float>(glm::length(step));

        // far away nobody sees the hooves
        const float exact = glm::distance(deer.at, eye) < 60.0 ? 0.25f : 0.6f;
        if (deer.walked > exact) {
            deer.walked = 0.0f;
            const auto heightAt = [&](const glm::dvec2 at) { return calc::surface_height(static_cast<float>(at.x), static_cast<float>(at.y), seed); };
            const float front = heightAt(deer.at + forward * 0.5), behind = heightAt(deer.at - forward * 0.5);

            // no way through water and up a cliff: it turns
            if (front < 0.6f || std::abs(front - behind) > 1.3f) {
                deer.at = before;
                deer.ground = heightAt(before);
                deer.wantedYaw = wrapped(deer.yaw + 1.9f);
                deer.pause = 1.5f;
            } else {
                deer.ground = 0.5f * (front + behind);
                deer.slope = std::atan(front - behind);
            }
        }

        // the faster, the longer the strides
        const float last = deer.phase;
        deer.phase += deer.speed * dt / glm::mix(1.5f, 4.4f, glm::smoothstep(1.5f, 9.0f, deer.speed));
        if (std::floor(deer.phase * 2.0f) != std::floor(last * 2.0f)) {
            const double side = std::fmod(deer.phase, 1.0f) < 0.5f ? 0.09 : -0.09;
            prints.push_back({.at = deer.at + glm::dvec2(forward.y, -forward.x) * side, .yaw = deer.yaw});
        }
        if (deer.phase > 1024.0f) deer.phase -= 1024.0f;
    }

    void Wildlife::addDeer(const Group &group) {
        const auto room = MAX_DEER - std::min(MAX_DEER, animals.size());
        for (const Deer &deer: group.herd | std::views::take(room)) {
            const float drawn = part(deer.dice, 2), age = part(deer.dice, 3);
            glm::vec3 colour = glm::mix(glm::vec3(0.20f, 0.105f, 0.045f), glm::vec3(0.26f, 0.15f, 0.07f), drawn);
            if (group.species == Species::REINDEER) colour = glm::mix(glm::vec3(0.15f, 0.12f, 0.095f), glm::vec3(0.30f, 0.26f, 0.21f), drawn);
            if (group.species == Species::ANTELOPE) colour = glm::mix(glm::vec3(0.36f, 0.20f, 0.08f), glm::vec3(0.42f, 0.26f, 0.12f), drawn);
            const bool fawn = age < 0.18f;
            animals.push_back({.at = {deer.at.x, deer.ground, deer.at.y},
                               .velocity = deer.speed * glm::vec3(std::sin(deer.yaw), std::sin(deer.slope), std::cos(deer.yaw)),
                               .yaw = deer.yaw,
                               .pitch = deer.slope,
                               .phase = deer.phase,
                               .effort = glm::smoothstep(0.0f, 9.0f, deer.speed),
                               .head = deer.head,

                               // the shoulder at 1.1 .. 1.4 m as a red deer or an eland: the grass does not hide it
                               .scale = fawn ? 0.8f : 1.2f + 0.33f * age,
                               .colour = colour,
                               .stag = !fawn && drawn < (group.species == Species::DEER ? 0.35f : 0.8f),
                               .kind = AnimalKind::DEER});
        }
    }

    glm::dvec3 Wildlife::flockAt(const Group &group, const double time) {
        const uint32_t dice = group.dice;
        const bool travelling = group.species == Species::GOOSE;

        // m/s along the loop
        const double speed = travelling ? 15.0 : 11.0, wide = travelling ? 260.0 + 120.0 * part(dice, 7) : 24.0 + 38.0 * part(dice, 7);
        const double turn = (part(dice, 8) < 0.5f ? 1.0 : -1.0) * speed / wide * time + TWO_PI * part(dice, 9);
        const double narrow = wide * (0.55 + 0.4 * part(dice, 10));
        const double lean = TWO_PI * part(dice, 11);
        const glm::dvec2 on = {wide * std::sin(turn), narrow * std::cos(turn) + 0.25 * narrow * std::sin(2.0 * turn)};
        return {on.x * std::cos(lean) - on.y * std::sin(lean), (travelling ? 9.0 : 3.5) * wander(0.35 * time, dice, 12), on.x * std::sin(lean) + on.y * std::cos(lean)};
    }

    glm::dvec3 Wildlife::birdAt(const Group &group, const uint32_t index, const double time) {
        const uint32_t dice = calc::hash_lattice({static_cast<int>(index), 7, 2}, group.dice);
        switch (group.species) {
            case Species::GOOSE: {
                // a wedge behind the first one, never quite even
                const glm::dvec3 lead = flockAt(group, time), next = flockAt(group, time + 0.1);
                const glm::dvec3 forward = glm::normalize(glm::dvec3(next.x - lead.x, 0.0, next.z - lead.z));
                const double rank = std::ceil(index / 2.0), side = index % 2u == 0u ? 1.0 : -1.0;
                const double back = rank * 1.9 + 0.5 * wander(time, dice, 0), out = side * (rank * 1.5 + 0.4 * wander(time, dice, 3));
                return flockAt(group, time - back / 15.0) + out * glm::dvec3(forward.z, 0.0, -forward.x) + glm::dvec3(0.0, 0.5 * wander(time, dice, 6), 0.0);
            }
            case Species::GULL:
            case Species::EAGLE: {
                // each circles for itself around a spot that drifts
                const bool eagle = group.species == Species::EAGLE;
                const double radius = eagle ? 28.0 + 30.0 * part(dice, 1) : 9.0 + 16.0 * part(dice, 1), speed = eagle ? 10.0 : 7.5;
                const double turn = (part(dice, 2) < 0.5f ? 1.0 : -1.0) * speed / radius * time + TWO_PI * part(dice, 3);
                const glm::dvec3 spot = {60.0 * wander(0.10 * time, dice, 4), 7.0 * wander(0.4 * time, dice, 7), 60.0 * wander(0.10 * time, dice, 10)};
                return spot + radius * glm::dvec3(std::sin(turn), 0.05 * std::sin(turn * 0.7), std::cos(turn));
            }
            default: {
                // a cloud that stretches and folds
                const double reach = 2.2 + 0.09 * group.count;
                const glm::dvec3 own = {reach * 2.0 * (part(dice, 1) - 0.5) + 0.9 * reach * wander(1.3 * time, dice, 4),
                                        reach * 1.1 * (part(dice, 2) - 0.5) + 0.5 * reach * wander(1.5 * time, dice, 7),
                                        reach * 2.0 * (part(dice, 3) - 0.5) + 0.9 * reach * wander(1.2 * time, dice, 10)};
                return flockAt(group, time - 0.35 * part(dice, 13)) + own;
            }
        }
    }

    void Wildlife::addBirds(Group &group, const float dt, const double time, const WildlifeSurroundings &around) {
        // they roost at night and hide from a storm; then they climb away and get lost in the distance
        const bool sleeps = around.sun < -0.03f || around.storm > 0.62f;
        group.gone = std::clamp(group.gone + (sleeps ? dt : -dt) / 14.0f, 0.0f, 1.0f);
        if (group.gone >= 1.0f) return;
        const auto taken = static_cast<size_t>(std::ranges::count(animals, AnimalKind::BIRD, &Animal::kind));
        const auto count = static_cast<uint32_t>(std::min<size_t>(group.count, MAX_BIRDS - taken));

        // m from wing to wing, beats per s, the share of the time they flap
        const float span = group.species == Species::GOOSE ? 1.6f : group.species == Species::GULL ? 1.25f : group.species == Species::EAGLE ? 2.1f : glm::mix(0.32f, 0.95f, part(group.dice, 23));
        const double beats = group.species == Species::GOOSE ? 3.6 : group.species == Species::GULL ? 2.6 : group.species == Species::EAGLE ? 1.8 : glm::mix(9.0f, 4.0f, part(group.dice, 23));
        for (uint32_t i = 0; i < count; ++i) {
            constexpr double STEP = 0.08;
            const BirdCall call = group.species == Species::GOOSE ? BirdCall::HONK : group.species == Species::GULL ? BirdCall::GULL : group.species == Species::EAGLE ? BirdCall::EAGLE : BirdCall::SONG;
            const uint32_t dice = calc::hash_lattice({static_cast<int>(i), 7, 2}, group.dice);
            const glm::dvec3 before = birdAt(group, i, time - STEP), now = birdAt(group, i, time), after = birdAt(group, i, time + STEP);
            const glm::dvec3 velocity = (after - before) / (2.0 * STEP), pull = (after - 2.0 * now + before) / (STEP * STEP);
            const double speed = std::max(glm::length(velocity), 0.1);
            const glm::dvec3 right = glm::normalize(glm::dvec3(-velocity.z, 0.0, velocity.x) + 1e-9);
            const auto resting = static_cast<float>(0.5 + 0.5 * wander(1.6 * time, dice, 20));
            const float flaps = group.species == Species::GOOSE ? 1.0f
                                : group.species == Species::SONGBIRD ? glm::smoothstep(0.12f, 0.4f, resting)
                                                                     : glm::smoothstep(0.62f, 0.8f, resting);
            glm::vec3 colour = glm::mix(glm::vec3(0.035f, 0.032f, 0.035f), glm::vec3(0.10f, 0.075f, 0.05f), part(group.dice, 14));
            if (group.species == Species::GOOSE) colour = {0.17f, 0.14f, 0.11f};
            if (group.species == Species::GULL) colour = {0.62f, 0.64f, 0.66f};
            if (group.species == Species::EAGLE) colour = {0.075f, 0.050f, 0.032f};
            animals.push_back({.at = group.home + now + glm::dvec3(0.0, 90.0 * group.gone * group.gone, 0.0),
                               .velocity = velocity,
                               .yaw = yawOf(velocity),
                               .pitch = static_cast<float>(std::asin(std::clamp(velocity.y / speed, -0.7, 0.7))),
                               .roll = static_cast<float>(std::clamp(std::atan(glm::dot(pull, right) / 9.8), -1.0, 1.0)),
                               .phase = static_cast<float>(std::fmod(time * beats * (0.9 + 0.2 * part(dice, 15)) + part(dice, 16), 64.0)),
                               .effort = flaps,
                               .scale = span * (0.9f + 0.2f * part(dice, 17)) * (1.0f - glm::smoothstep(0.7f, 1.0f, group.gone)),
                               .colour = colour,
                               .kind = AnimalKind::BIRD,
                               .call = call});
        }
    }

    glm::dvec3 Wildlife::fishAt(const Group &group, const uint32_t index, const double time) {
        const uint32_t dice = calc::hash_lattice({static_cast<int>(index), 7, 2}, group.dice);
        const double wide = 4.0 + 7.0 * part(group.dice, 7), lag = 1.2 * part(dice, 5);
        const double turn = (part(group.dice, 8) < 0.5f ? 1.0 : -1.0) * 0.9 / wide * (time - lag) + TWO_PI * part(group.dice, 9);
        const double reach = 0.5 + 0.035 * group.count;
        return {wide * std::sin(turn) + reach * (2.0 * part(dice, 1) - 1.0) + 0.35 * reach * wander(0.7 * time, dice, 10),
                0.35 * reach * (2.0 * part(dice, 2) - 1.0) + 0.3 * wander(0.5 * time, dice, 13),
                0.8 * wide * std::cos(turn) + reach * (2.0 * part(dice, 3) - 1.0) + 0.35 * reach * wander(0.8 * time, dice, 16)};
    }

    void Wildlife::addFish(const Group &group, const double time, const WildlifeSurroundings &around) {
        const auto taken = static_cast<size_t>(std::ranges::count(animals, AnimalKind::FISH, &Animal::kind));
        const auto count = static_cast<uint32_t>(std::min<size_t>(group.count, MAX_FISH - taken));
        constexpr std::array REEF = {glm::vec3(0.75f, 0.33f, 0.03f), glm::vec3(0.75f, 0.62f, 0.06f), glm::vec3(0.05f, 0.22f, 0.62f), glm::vec3(0.62f, 0.10f, 0.09f)};
        const bool reef = group.species == Species::REEF_FISH;
        const glm::vec3 colour = reef ? REEF[group.dice % REEF.size()] : glm::mix(glm::vec3(0.24f, 0.30f, 0.34f), glm::vec3(0.36f, 0.36f, 0.30f), part(group.dice, 15));
        const float size = reef ? 0.12f + 0.12f * part(group.dice, 16) : 0.18f + 0.35f * part(group.dice, 16) * part(group.dice, 16);
        for (uint32_t i = 0; i < count; ++i) {
            constexpr double STEP = 0.05;
            const uint32_t dice = calc::hash_lattice({static_cast<int>(i), 7, 2}, group.dice);
            const glm::dvec3 now = fishAt(group, i, time);
            const glm::vec3 velocity = (fishAt(group, i, time + STEP) - now) / STEP;

            // they give way to whoever dives through the school
            glm::dvec3 at = group.home + now;
            const glm::dvec3 apart = at - around.camera;
            const double distance = std::max(glm::length(apart), 0.05);
            at += apart / distance * 2.2 * std::exp(-distance * distance / 6.0);
            at.y = std::min(at.y, -0.6);
            animals.push_back({.at = at,
                               .velocity = velocity,
                               .yaw = yawOf(velocity),
                               .pitch = std::clamp(velocity.y / std::max(glm::length(velocity), 0.1f), -0.5f, 0.5f),
                               .phase = static_cast<float>(std::fmod(time * (1.8 + 0.8 * part(dice, 18)) + part(dice, 19), 64.0)),
                               .effort = 0.6f + 0.4f * part(dice, 20),
                               .scale = size * (0.8f + 0.4f * part(dice, 21)),
                               .colour = colour * (0.8f + 0.4f * part(dice, 22)),
                               .kind = AnimalKind::FISH});
        }
    }
} // namespace merutilm::biome
