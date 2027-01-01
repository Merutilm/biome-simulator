//
// Created by Claude Opus 5.6 on 2027-01-01.
//

#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <random>
#include <vector>
#include "HeadlessCompute.hpp"
#include "terrain/Breakers.hpp"

namespace {
    /** water_waves.glsl and Breakers.hpp: the water of the breakers from deep water to high on the beach. */
    void compareBreakers(const std::filesystem::path &shaders) {
        constexpr uint32_t COUNT = 1 << 16;
        constexpr std::array<uint32_t, 2> BINDINGS = {0, 1};
        HeadlessCompute gpu;
        const HeadlessCompute::Pipeline pass = gpu.createPipeline(shaders / "shore_waves.comp.spv", BINDINGS, sizeof(uint32_t));
        const HeadlessCompute::Buffer places = gpu.createBuffer(2 * sizeof(glm::vec4) * COUNT), heights = gpu.createBuffer(sizeof(float) * COUNT);
        std::mt19937 random(13);
        const auto between = [&random](const float low, const float high) { return std::uniform_real_distribution(low, high)(random); };
        std::vector<glm::vec4> inputs(2 * COUNT);
        for (uint32_t i = 0; i < COUNT; ++i) {
            const float depth = between(-4.0f, 20.0f), ground = between(-2.0f, 2.0f) - depth, sea = i % 3 == 0 ? 0.0f : i % 3 == 1 ? 1.0f : between(0.0f, 1.0f);
            inputs[2 * i] = {between(-2000.0f, 2000.0f), between(-2000.0f, 2000.0f), depth, ground};
            inputs[2 * i + 1] = {ground > 0.0f ? ground + between(0.0f, 1.0f) : 0.0f, between(0.0f, 4000.0f), between(0.0f, calc::SHORE_WAVES), sea};
        }
        std::memcpy(places.mapped, inputs.data(), places.size);
        gpu.run(pass, BINDINGS, std::array{places, heights}, &COUNT, sizeof(COUNT), {COUNT / 64, 1, 1});
        const auto *result = static_cast<const float *>(heights.mapped);
        for (uint32_t i = 0; i < COUNT; ++i) {
            const glm::vec4 &at = inputs[2 * i], &sea = inputs[2 * i + 1];

            // where a crest arrives one of them may already be at the next one
            const float waves = calc::shore_waves(calc::shore_shift({at.x, at.y}), at.z, sea.z, sea.w), sheet = waves + 0.5f * calc::shore_front(sea.w);
            if (std::abs(waves - std::round(waves)) < 1e-3f || std::abs(sheet - std::round(sheet)) < 1e-3f) continue;
            differences["breakers"].add(calc::shore_height({at.x, at.y}, at.z, at.w, sea.x, sea.y, sea.z, sea.w), result[i], {.name = "shore"}, {at.x, at.w, at.y}, 0.02f);
        }
        differences["breakers"].finishPlace();
    }
} // namespace
