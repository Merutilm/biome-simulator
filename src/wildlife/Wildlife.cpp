//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "Wildlife.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include "WildlifeMath.hpp"
#include "terrain/Climate.hpp"

namespace merutilm::biome {

    namespace {
        constexpr double TWO_PI = 6.283185307179586;

        /** Smooth wandering between -1 and 1 with a rhythm of its own for each key. */
        double wander(const double time, const uint32_t dice, const int32_t key) {
            const double a = part(dice, key), b = part(dice, key + 1), c = part(dice, key + 2);
            return 0.6 * std::sin(time * (0.35 + 0.5 * a) + TWO_PI * b) + 0.4 * std::sin(time * (0.9 + 0.8 * c) + TWO_PI * a);
        }

        /** Direction of a movement as FlyCamera::yaw. */
        float yawOf(const glm::vec3 &v) { return std::atan2(v.x, v.z); }
    } // namespace

    void Wildlife::update(const float dt, const double time, const uint32_t worldSeed, const WildlifeSurroundings &around) {
        if (worldSeed != seed) {
            herds.clear();
            flocks.clear();
            schools.clear();
            seed = worldSeed;
        }
        herds.update(dt, seed, around);
        animals.clear();
        const glm::dvec2 eye = {around.camera.x, around.camera.z};
        flocks.settle(eye, [worldSeed](const glm::ivec2 cell) { return bornFlock(cell, worldSeed); });
        schools.settle(eye, [worldSeed](const glm::ivec2 cell) { return bornSchool(cell, worldSeed); });
        for (Group &group: flocks.getGroups()) {
            if (group.species != Species::NONE) addBirds(group, dt, time, around);
        }
        for (const Group &group: schools.getGroups()) {
            if (group.species != Species::NONE) addFish(group, time, around);
        }
    }

    Wildlife::Group Wildlife::bornSchool(const glm::ivec2 cell, const uint32_t seed) {
        Group group = {.cell = cell, .dice = calc::hash_lattice({cell.x, 103, cell.y}, seed + 940u)};
        const uint32_t dice = group.dice;

        // some cells are empty: these need no look at the land
        if (part(dice, 2) > 0.85f) return group;
        const glm::vec2 xz = glm::vec2((glm::dvec2(cell) + 0.2 + 0.6 * glm::dvec2(part(dice, 0), part(dice, 1))) * 34.0);
        const float x = xz.x, z = xz.y, ground = calc::surface_height(x, z, seed);
        group.home = {x, ground, z};
        const BiomeSample sample = climate::sample(xz, ground, 1.0f, seed);
        if (ground > -3.0f || sample.temperature < -4.0f) return group;
        group.species = sample.temperature > 19.0f && ground > -45.0f ? Species::REEF_FISH : Species::SEA_FISH;
        group.count = 14 + static_cast<uint32_t>(40.0f * part(dice, 3) * part(dice, 3));

        // the bed rises somewhere on their round: over its highest place they still have to fit
        float bed = ground;
        for (uint32_t i = 0; i < 8; ++i) {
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

    Wildlife::Group Wildlife::bornFlock(const glm::ivec2 cell, const uint32_t seed) {
        Group group = {.cell = cell, .dice = calc::hash_lattice({cell.x, 102, cell.y}, seed + 940u)};
        const uint32_t dice = group.dice;

        // some cells are empty: these need no look at the land
        if (part(dice, 2) > 0.6f) return group;
        const glm::vec2 xz = glm::vec2((glm::dvec2(cell) + 0.2 + 0.6 * glm::dvec2(part(dice, 0), part(dice, 1))) * 95.0);
        const float x = xz.x, z = xz.y, ground = calc::surface_height(x, z, seed);
        group.home = {x, ground, z};
        const BiomeSample sample = climate::sample(xz, ground, 1.0f, seed);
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
        for (uint32_t i = 0; i < 8; ++i) {
            const auto a = static_cast<float>(TWO_PI * i / 8.0);
            highest = std::max(highest, calc::surface_height(x + loop * std::sin(a), z + loop * std::cos(a), seed));
        }
        const float lowest = group.species == Species::GOOSE ? 55.0f : group.species == Species::EAGLE ? 45.0f : group.species == Species::GULL ? 17.0f : 12.0f;
        group.home.y = highest + lowest + (group.species == Species::SONGBIRD ? 12.0f : 45.0f) * part(dice, 6);
        return group;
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
        const uint32_t dice = calc::hash_lattice({static_cast<int32_t>(index), 7, 2}, group.dice);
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
            const uint32_t dice = calc::hash_lattice({static_cast<int32_t>(i), 7, 2}, group.dice);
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
        const uint32_t dice = calc::hash_lattice({static_cast<int32_t>(index), 7, 2}, group.dice);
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
            const uint32_t dice = calc::hash_lattice({static_cast<int32_t>(i), 7, 2}, group.dice);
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
