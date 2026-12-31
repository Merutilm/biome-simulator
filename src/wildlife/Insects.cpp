//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "Insects.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include "WildlifeMath.hpp"
#include "terrain/Climate.hpp"

namespace merutilm::biome {

    namespace {
        constexpr double TWO_PI = 6.283185307179586;

        // s, for the speed along a path
        constexpr double STEP = 1.0 / 60.0;

        double eased(const double u) { return u * u * (3.0 - 2.0 * u); }

        float toward(const glm::dvec3 &way) { return static_cast<float>(std::atan2(way.x, way.z)); }

        /** GRASS_HEIGHT of climate.glsl for the biomes that flower (m). */
        float bloomHeight(const Biome biome) {
            switch (biome) {
                case Biome::LAVENDER: return 0.62f;
                case Biome::HEATH: return 0.32f;
                case Biome::MEDITERRANEAN: return 0.32f;
                case Biome::GRASSLAND: return 0.55f;
                case Biome::TEMPERATE_FOREST: return 0.38f;
                case Biome::ALPINE: return 0.20f;
                default: return 0.42f;
            }
        }
    } // namespace

    float Insects::flowerShare(const Biome biome, const glm::vec2 xz, const uint32_t seed) {
        switch (biome) {
            case Biome::FLOWER_MEADOW: return 0.5f;
            case Biome::LAVENDER: return 0.85f;
            case Biome::HEATH: return 0.72f;
            case Biome::MEDITERRANEAN: return 0.15f;
            case Biome::GRASSLAND:
            case Biome::TEMPERATE_FOREST:
            case Biome::ALPINE: return calc::gradient_noise({xz.x / 22.0f, xz.y / 22.0f, 6.7f}, seed + 121u) > 0.1f ? 0.35f : 0.0f;
            default: return 0.0f;
        }
    }

    Insects::Patch Insects::born(const glm::ivec2 cell, const uint32_t seed) {
        Patch patch = {.cell = cell, .dice = calc::hash_lattice({cell.x, 105, cell.y}, seed + 940u)};
        for (uint32_t i = 0; i < TRIES; ++i) {
            const auto key = static_cast<int32_t>(40 + 2 * i);
            const glm::dvec2 at = (glm::dvec2(cell) + glm::dvec2(part(patch.dice, key), part(patch.dice, key + 1))) * EDGE;
            const glm::vec2 xz = glm::vec2(at);
            const calc::TerrainColumn column = calc::terrain_column(xz, seed);
            const float ground = calc::surface_height(column, seed);
            if (ground > 0.5f) {
                const BiomeSample sample = climate::sample(xz, ground, 1.0f, seed);
                patch.temperature = sample.temperature;
                const calc::InlandWater &water = column.water;
                const bool lake = water.kind == calc::InlandWater::RIVER || water.kind == calc::InlandWater::LAKE;
                float level = lake && water.weight > 0.5f && glm::length(water.flow) < 1.2f ? water.level : -1e9f;
                if (column.swamp > 0.5f) level = std::max(level, calc::swamp_level(column.height, calc::swamp_standing_at(xz, column.height, seed)));
                const float share = flowerShare(sample.primary, xz, seed);
                if (level > ground + 0.12f) {
                    // in shallow water stand the reeds: over them, not between them
                    constexpr float OPEN = 0.5f, REEDS = 1.0f;
                    patch.waters.push_back({{at.x, level + (level > ground + OPEN ? 0.0f : REEDS), at.y}, {}});
                } else if (share > 0.0f && !lake && water.heat <= 0.0f) {
                    // on a plane, or they would fly into the next hump
                    constexpr float SPAN = 1.5f, BUMP = 0.15f;
                    const glm::vec2 high = {calc::surface_height(xz.x + SPAN, xz.y, seed), calc::surface_height(xz.x, xz.y + SPAN, seed)};
                    const glm::vec2 low = {calc::surface_height(xz.x - SPAN, xz.y, seed), calc::surface_height(xz.x, xz.y - SPAN, seed)};
                    const glm::vec2 slope = 0.5f * (high - low) / SPAN, bump = glm::abs(0.5f * (high + low) - ground);
                    if (glm::length(slope) < 0.6f && std::max(bump.x, bump.y) < BUMP) patch.blooms.push_back({{at.x, ground, at.y}, slope});
                    patch.share = std::max(patch.share, share);
                    patch.tall = std::max(patch.tall, bloomHeight(sample.primary));
                }
                patch.leafy = patch.leafy || BIOME_VEGETATION[static_cast<size_t>(sample.primary)].trees > 1.0f / 800.0f;
            }
        }
        return patch;
    }

    void Insects::update(const float dt, const double now, const uint32_t worldSeed, const WildlifeSurroundings &surroundings) {
        time = now;
        seed = worldSeed;
        camera = surroundings.camera;
        patches.settle({camera.x, camera.z}, [worldSeed](const glm::ivec2 cell) { return born(cell, worldSeed); });

        // nobody flies in the rain or in a gale
        const float fair = (1.0f - glm::smoothstep(0.02f, 0.15f, around.rain)) * (1.0f - glm::smoothstep(0.35f, 0.55f, surroundings.storm));
        day = follow(day, fair * glm::smoothstep(0.05f, 0.14f, surroundings.sun), dt, 2.0f);
        night = follow(night, fair * glm::smoothstep(-0.03f, -0.10f, surroundings.sun), dt, 2.0f);

        // the lamp draws the moths of the neighbourhood, one after the other
        const auto &known = patches.getGroups();
        const bool warm = std::ranges::any_of(known, [](const Patch &patch) { return (patch.leafy || patch.share > 0.0f) && patch.temperature > 8.0f; });
        gathered = around.lamp && warm ? std::min(gathered + night * dt / 18.0f, 1.0f) : std::max(gathered - dt / 2.5f, 0.0f);
        const glm::dvec3 lit = camera + 2.4 * glm::dvec3(around.forward) + glm::dvec3(0.0, 0.15, 0.0), before = meeting;
        const double way = 1.0 - std::exp(-static_cast<double>(dt) / 1.2);
        const bool elsewhere = glm::distance(meeting, lit) > 12.0;
        meeting = elsewhere ? lit : glm::mix(meeting, lit, way);
        drift = dt > 0.0f && !elsewhere ? glm::clamp(glm::vec3(meeting - before) / dt, -8.0f, 8.0f) : glm::vec3(0.0f);
    }

    glm::dvec3 Insects::spotOf(const Patch &patch, const AnimalKind kind, const uint32_t dice, const int32_t k) {
        const bool bee = kind == AnimalKind::BEE, dragonfly = kind == AnimalKind::DRAGONFLY;
        const std::vector<Station> &stations = dragonfly ? patch.waters : patch.blooms;

        // a bee stays with the flowers of one place
        const uint32_t chosen = calc::hash_lattice({bee ? 0 : k, 31, 7}, dice), own = calc::hash_lattice({k, 37, 5}, dice);
        const Station &station = stations[chosen % stations.size()];
        const double reach = bee ? 2.0 : dragonfly ? 1.6 : 1.8, angle = TWO_PI * part(own, 0), away = reach * std::sqrt(part(own, 1));
        const glm::dvec2 aside = {away * std::sin(angle), away * std::cos(angle)};
        const double above = dragonfly ? 0.55 + 1.2 * part(own, 2) * part(own, 2) : patch.tall * (0.80 + 0.35 * part(own, 2)) + (bee ? 0.05 : 0.02);
        return station.at + glm::dvec3(aside.x, glm::dot(aside, glm::dvec2(station.slope)) + above, aside.y);
    }

    glm::dvec3 Insects::pathOf(const Patch &patch, const AnimalKind kind, const uint32_t dice, const double time, Animal *out) {
        const bool bee = kind == AnimalKind::BEE, dragonfly = kind == AnimalKind::DRAGONFLY, flutters = !bee && !dragonfly;

        // each visit is a rest and the way to the next place; one flight in three passes over the flowers and does not land for long
        const double cycle = bee ? 2.4 + 1.6 * part(dice, 1) : dragonfly ? 2.6 + 2.4 * part(dice, 1) : 7.0 + 5.0 * part(dice, 1);
        const double turn = time / cycle + 64.0 * part(dice, 2);
        const auto k = static_cast<int32_t>(std::floor(turn));
        const uint32_t now = calc::hash_lattice({k, 41, 3}, dice);
        const glm::dvec3 last = spotOf(patch, kind, dice, k - 1), from = spotOf(patch, kind, dice, k), to = spotOf(patch, kind, dice, k + 1);

        // the fast ones take as long as the way asks for
        const double way = glm::distance(from, to);
        const double moves = flutters ? std::clamp(way / 3.0, cycle * (0.45 + 0.42 * part(now, 0)), 0.92 * cycle) : std::clamp(way / (bee ? 1.8 : 5.5), 0.45, 0.9 * cycle);
        const double u = std::max((turn - k) * cycle - (cycle - moves), 0.0) / moves;
        const double on = 4.0 * u * (1.0 - u);
        glm::dvec3 at = glm::mix(from, to, eased(u));
        double swerve = 0;
        if (flutters) {
            // up and down and to and fro, never straight
            const double open = std::sqrt(on);
            at += 0.55 * on * glm::dvec3(wander(5.5 * time, dice, 4), 0.35, wander(5.5 * time, dice, 7)) +
                  glm::dvec3(0.0, open * (0.10 * std::abs(std::sin(TWO_PI * 0.85 * time + 9.0 * part(dice, 10))) + 0.13 * wander(7.0 * time, dice, 11)), 0.0);
            swerve = 0.9 * open * wander(5.0 * time, dice, 14);
        } else {
            // it stands in the air, never quite still
            const double shakes = bee ? 0.015 : 0.012;
            at += shakes * glm::dvec3(wander(16.0 * time, dice, 4), 0.8 * wander(19.0 * time, dice, 7), wander(16.0 * time, dice, 10));
            at.y += on * (bee ? 0.12 : 0.10);
        }
        if (out == nullptr) return at;

        // it keeps the direction it came from and turns just before it leaves
        const float came = toward(from - last), goes = toward(to - from);
        const double left = (cycle - moves) - (turn - k) * cycle;
        const auto turned = static_cast<float>(u > 0.0 ? 1.0 : eased(std::clamp(1.0 - left / (flutters ? 0.5 : 0.25), 0.0, 1.0)));
        out->yaw = wrapped(came + wrapped(goes - came) * turned + static_cast<float>(swerve));
        out->effort = flutters ? static_cast<float>(glm::smoothstep(0.0, 0.03, u) * (1.0 - glm::smoothstep(0.98, 1.0, u))) : 1.0f;
        out->pitch = flutters ? glm::mix(0.10f, 0.38f, out->effort) : bee ? -0.25f : -0.18f * static_cast<float>(on);
        out->roll = flutters ? 0.3f * static_cast<float>(on * wander(6.0 * time, dice, 17)) : 0.0f;

        // at rest the wings open and close slowly, some keep them shut
        const double shut = part(now, 1);
        out->folded = static_cast<float>(std::clamp(shut < 0.3 ? 1.0 : 0.55 + 0.45 * std::sin(TWO_PI * (0.18 + 0.2 * part(dice, 20)) * time + 40.0 * shut), 0.0, 1.0));
        const double beats = bee ? 40.0 : dragonfly ? 23.0 : 8.0 + 3.0 * part(dice, 19);
        out->phase = static_cast<float>(std::fmod(time * beats + part(dice, 18), 64.0));
        return at;
    }

    float Insects::sizeOf(const AnimalKind kind, const uint32_t dice, const uint32_t pattern) {
        const float own = 0.85f + 0.3f * part(dice, 22);
        switch (kind) {
            // honeybee, bumblebee
            case AnimalKind::BEE: return own * (pattern == 0 ? 0.016f : 0.025f);
            case AnimalKind::DRAGONFLY: return own * 0.082f;
            case AnimalKind::MOTH: return own * 0.045f;

            // white, brimstone, blue, orange, brown
            default: return own * std::array<float, 5>{0.072f, 0.080f, 0.050f, 0.096f, 0.070f}[pattern % 5];
        }
    }

    Animal Insects::flightOf(const Patch &patch, const AnimalKind kind, const uint32_t index, const double time) {
        const uint32_t dice = calc::hash_lattice({static_cast<int32_t>(index), 11, static_cast<int32_t>(kind)}, patch.dice);
        Animal one = {.kind = kind};
        one.at = pathOf(patch, kind, dice, time, &one);
        one.velocity = glm::vec3((pathOf(patch, kind, dice, time + STEP, nullptr) - one.at) / STEP);
        const float drawn = part(dice, 21);
        one.pattern = kind == AnimalKind::BUTTERFLY ? (drawn < 0.30f ? 0 : drawn < 0.45f ? 1 : drawn < 0.62f ? 2 : drawn < 0.80f ? 3 : 4)
                      : kind == AnimalKind::BEE     ? (drawn < 0.6f ? 0 : 1)
                                                    : static_cast<uint32_t>(2.999f * drawn);
        one.scale = sizeOf(kind, dice, one.pattern);
        return one;
    }

    Animal Insects::lampMoth(const uint32_t index) const {
        const uint32_t dice = calc::hash_lattice({static_cast<int32_t>(index), 13, 6}, seed);
        const auto placeAt = [&](const double t) {
            // round and round in the light, now and then away into the dark
            const double radius = 0.30 + 0.45 * part(dice, 1), turn = TWO_PI * (part(dice, 2) + (part(dice, 3) < 0.5f ? 1.0 : -1.0) * (0.35 + 0.30 * part(dice, 4)) * t);
            const double lost = glm::smoothstep(0.25, 0.75, wander(0.55 * t, dice, 5));
            const glm::dvec3 round = {radius * std::sin(turn), 0.55 * radius * std::sin(1.7 * turn + 3.0 * part(dice, 8)), radius * std::cos(turn)};
            const glm::dvec3 jumps = 0.16 * glm::dvec3(wander(9.0 * t, dice, 9), wander(11.0 * t, dice, 12), wander(9.0 * t, dice, 15));
            const double off = TWO_PI * part(dice, 18);
            return (1.0 + 0.8 * lost) * round + jumps + 2.6 * lost * glm::dvec3(std::sin(off), 0.5, std::cos(off));
        };
        const glm::dvec3 now = placeAt(time);
        Animal one = {.kind = AnimalKind::MOTH};
        one.velocity = glm::vec3((placeAt(time + STEP) - now) / STEP) + drift;
        one.at = meeting + now;
        one.yaw = toward(glm::dvec3(one.velocity));
        one.pitch = 0.35f;
        one.effort = 1.0f;
        one.phase = static_cast<float>(std::fmod(time * (11.0 + 3.0 * part(dice, 19)) + part(dice, 20), 64.0));
        one.pattern = static_cast<uint32_t>(2.999f * part(dice, 21));

        // they come one after the other
        one.scale = sizeOf(AnimalKind::MOTH, dice, 0) * glm::smoothstep(0.0f, 0.1f, gathered * 1.1f - 0.18f * static_cast<float>(index));
        return one;
    }

    void Insects::addTo(std::vector<Animal> &animals) const {
        const size_t first = animals.size();
        const auto add = [&](Animal one, const float reach) {
            // they give way to whoever comes near
            const glm::dvec3 apart = one.at - camera;
            const double distance = std::max(glm::length(apart), 0.05);
            const glm::dvec3 way = apart / distance;
            one.at += glm::dvec3(way.x, std::max(way.y, 0.0), way.z) * 1.1 * std::exp(-distance * distance / 0.8);
            one.scale *= 1.0f - glm::smoothstep(reach - 4.0f, reach, static_cast<float>(distance));
            if (one.scale > 0.002f && animals.size() - first < MAX_INSECTS) animals.push_back(one);
        };
        for (const Patch &patch: patches.getGroups()) {
            const double away = glm::distance((glm::dvec2(patch.cell) + 0.5) * EDGE, glm::dvec2(camera.x, camera.z)) - 0.71 * EDGE - 2.5;
            const float rich = std::min(patch.share / 0.5f, 1.0f) * static_cast<float>(patch.blooms.size()) / TRIES;
            const float wet = static_cast<float>(patch.waters.size()) / TRIES;
            const auto fly = [&](const AnimalKind kind, const float expected, const float out, const float reach) {
                if (expected <= 0.0f || out <= 0.01f || away > reach) return;
                const auto count = static_cast<uint32_t>(expected + part(patch.dice, 30 + static_cast<int32_t>(kind)));
                for (uint32_t i = 0; i < count; ++i) {
                    Animal one = flightOf(patch, kind, i, time);
                    one.scale *= out;
                    add(one, reach);
                }
            };
            const float warm = day * glm::smoothstep(10.0f, 13.0f, patch.temperature);
            fly(AnimalKind::BUTTERFLY, 2.4f * rich, warm, BUTTERFLY_REACH);
            fly(AnimalKind::BEE, 5.0f * rich, warm, BEE_REACH);
            fly(AnimalKind::DRAGONFLY, 1.8f * wet, day * glm::smoothstep(12.0f, 15.0f, patch.temperature), DRAGONFLY_REACH);
            fly(AnimalKind::MOTH, 0.7f * rich, night * glm::smoothstep(7.0f, 10.0f, patch.temperature), MOTH_REACH);
        }

        // two to five at the lamp, not the same number every night
        const uint32_t guests = 2 + static_cast<uint32_t>(3.999f * part(calc::hash_lattice({static_cast<int32_t>(time / 900.0), 14, 6}, seed), 0));
        for (uint32_t i = 0; i < guests && gathered > 0.0f; ++i) add(lampMoth(i), MOTH_REACH);
        std::stable_sort(animals.begin() + static_cast<std::ptrdiff_t>(first), animals.end(), [](const Animal &a, const Animal &b) { return a.kind < b.kind; });
    }
} // namespace merutilm::biome
