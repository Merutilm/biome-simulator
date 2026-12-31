//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <random>
#include <vector>
#include "HeadlessCompute.hpp"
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
} // namespace
