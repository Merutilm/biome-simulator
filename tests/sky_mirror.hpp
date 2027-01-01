//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <random>
#include <span>
#include <vector>
#include "HeadlessCompute.hpp"
#include "terrain/Climate.hpp"
#include "terrain/Wind.hpp"

namespace {
    /** wind.glsl and Wind.hpp near the origin and as far as one can walk. */
    void compareWind(const std::filesystem::path &shaders) {
        constexpr uint32_t COUNT = 1 << 17;
        constexpr std::array<uint32_t, 2> BINDINGS = {0, 1};
        HeadlessCompute gpu;
        const HeadlessCompute::Pipeline pass = gpu.createPipeline(shaders / "wind_force.comp.spv", BINDINGS, sizeof(uint32_t));
        const HeadlessCompute::Buffer places = gpu.createBuffer(sizeof(glm::vec4) * COUNT), forces = gpu.createBuffer(sizeof(float) * COUNT);
        std::mt19937 random(11);
        const auto between = [&random](const float low, const float high) { return std::uniform_real_distribution(low, high)(random); };
        std::vector<glm::vec4> inputs(COUNT);
        for (uint32_t i = 0; i < COUNT; ++i) {
            const float reach = i % 2 == 0 ? 2000.0f : 400000.0f;
            inputs[i] = {between(-reach, reach), between(-reach, reach), between(0.0f, i % 2 == 0 ? 200.0f : 20000.0f), i % 3 == 0 ? between(0.0f, 1.0f) : 0.0f};
        }
        std::memcpy(places.mapped, inputs.data(), places.size);
        gpu.run(pass, BINDINGS, std::array{places, forces}, &COUNT, sizeof(COUNT), {COUNT / 64, 1, 1});
        const auto *result = static_cast<const float *>(forces.mapped);
        for (uint32_t i = 0; i < COUNT; ++i) {
            const glm::vec4 &at = inputs[i];
            const Place place = {.name = "wind"};

            // far out the coordinates have steps of some cm
            const bool far = i % 2 != 0;
            differences[far ? "wind far out" : "wind"].add(calc::wind_force({at.x, at.y}, at.z, at.w), result[i], place, {at.x, at.z, at.y}, far ? 0.05f : 2e-3f);
        }
        for (const char *name: {"wind", "wind far out"}) differences[name].finishPlace();
    }

    /** climate.glsl and Climate.hpp: the snow on the trees near the camera and on the impostors behind them. */
    void compareSnowLoad(const std::filesystem::path &shaders) {
        constexpr uint32_t COUNT = 1 << 15;
        constexpr std::array<uint32_t, 2> BINDINGS = {0, 1};
        HeadlessCompute gpu;
        const HeadlessCompute::Pipeline pass = gpu.createPipeline(shaders / "snow_load.comp.spv", BINDINGS, sizeof(uint32_t));
        const HeadlessCompute::Buffer climates = gpu.createBuffer(2 * sizeof(glm::vec4) * COUNT), loads = gpu.createBuffer(2 * sizeof(float) * COUNT);
        std::mt19937 random(12);
        const auto between = [&random](const float low, const float high) { return std::uniform_real_distribution(low, high)(random); };
        std::vector<glm::vec4> inputs(2 * COUNT);
        for (uint32_t i = 0; i < COUNT; ++i) {
            constexpr float BIOMES = static_cast<float>(Biome::COUNT) - 0.01f;
            inputs[2 * i] = {std::floor(between(0.0f, BIOMES)), std::floor(between(0.0f, BIOMES)), between(0.0f, 0.5f), between(-16.0f, 6.0f)};
            inputs[2 * i + 1] = {between(-9000.0f, 9000.0f), between(0.0f, 8000.0f), between(-9000.0f, 9000.0f), i % 2 == 0 ? 0.0f : between(0.0f, 0.6f)};
        }
        std::memcpy(climates.mapped, inputs.data(), climates.size);
        gpu.run(pass, BINDINGS, std::array{climates, loads}, &COUNT, sizeof(COUNT), {COUNT / 64, 1, 1});
        const auto *result = static_cast<const float *>(loads.mapped);
        for (uint32_t i = 0; i < COUNT; ++i) {
            const glm::vec4 &at = inputs[2 * i], &ground = inputs[2 * i + 1];
            const BiomeSample there = {static_cast<Biome>(at.x), static_cast<Biome>(at.y), at.z, at.w, 0.5f};
            const float up = 0.4f + 0.6f * static_cast<float>(i % 64) / 63.0f;
            differences["cover of snow"].add(climate::snow_cover(there, glm::vec3(ground), ground.w), result[2 * i], {.name = "snow"}, {ground.x, at.w, ground.z}, 2e-3f);
            differences["load of snow"].add(climate::snow_load(there, glm::vec3(ground), up, ground.w), result[2 * i + 1], {.name = "snow"}, {ground.x, at.w, ground.z}, 2e-3f);
        }
        for (const char *name: {"cover of snow", "load of snow"}) differences[name].finishPlace();
    }

    /** night_events.glsl: as many shooting stars as planned, high enough to be seen, and none cut off by the next one. */
    void checkShootingStars(const std::filesystem::path &shaders) {
        constexpr uint32_t COUNT = 1 << 13;
        constexpr std::array<uint32_t, 1> BINDINGS = {0};
        HeadlessCompute gpu;
        const HeadlessCompute::Pipeline pass = gpu.createPipeline(shaders / "shooting_stars.comp.spv", BINDINGS, sizeof(uint32_t));
        const HeadlessCompute::Buffer stars = gpu.createBuffer(sizeof(glm::vec4) * COUNT);
        gpu.run(pass, BINDINGS, std::array{stars}, &COUNT, sizeof(COUNT), {COUNT / 64, 1, 1});
        const std::span<const glm::vec4> all(static_cast<const glm::vec4 *>(stars.mapped), COUNT);
        const auto seen = static_cast<float>(std::ranges::count_if(all, [](const glm::vec4 &s) { return s.x > 0.0f; }));
        const auto bright = static_cast<float>(std::ranges::count_if(all, [](const glm::vec4 &s) { return s.x > 1.0f; }));
        const Place place = {.name = "shooting stars"};
        differences["shooting stars per epoch"].add(0.225f, seen / COUNT, place, {}, 0.02f);
        differences["share of the bright ones"].add(0.045f, bright / std::max(seen, 1.0f), place, {}, 0.025f);
        Difference &wrong = differences["shooting stars low, rising or cut off"];
        for (const glm::vec4 &s: all) wrong.add(0.0f, s.y < 0.19f || s.z > 0.0f || s.w > 9.0f ? 1.0f : 0.0f, place, {s.y, s.z, s.w}, 0.0f);
        for (const char *name: {"shooting stars per epoch", "share of the bright ones", "shooting stars low, rising or cut off"}) {
            Difference &d = differences[name];
            if (d.beyondHere > 0) d.failed.push_back(d.where);
            d.finishPlace();
        }
    }
} // namespace
