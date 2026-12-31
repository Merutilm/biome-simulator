//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Trodden grass, dew and frost in C++ and in the shaders: part of mirror_tests.cpp.

#pragma once
#include "terrain/Rime.hpp"
#include "vegetation/TroddenMap.hpp"

namespace {
    // grass_rules.comp
    struct GrassInput {
        float before, depth, duration, age, dice;
        glm::vec3 sun;
        float temperature, moisture, fall, cloudy;
        glm::ivec2 chunk;
        glm::vec2 local;
    };
    static_assert(sizeof(GrassInput) == 64);

    struct GrassOutput {
        float share, fall, dew, frost, there;
        glm::vec2 way;
        float unused;
    };

    void compareGrass(const std::filesystem::path &shaders) {
        constexpr uint32_t COUNT = 4096;

        // the last steps are 20 s old, the first ones 100 s
        constexpr float TIME = 200.5f;
        constexpr std::array<uint32_t, 3> BINDINGS = {0, 1, 2};
        HeadlessCompute gpu;
        const HeadlessCompute::Pipeline pass = gpu.createPipeline(shaders / "grass_rules.comp.spv", BINDINGS, 2 * sizeof(float));
        const std::array buffers = {gpu.createBuffer(sizeof(GrassInput) * COUNT), gpu.createBuffer(sizeof(GrassOutput) * COUNT),
                                    gpu.createBuffer(sizeof(Press) * TroddenMap::SIDE * TroddenMap::SIDE)};

        // a crooked walk far from the origin, on both sides of a chunk
        std::mt19937 random(7);
        const auto any = [&](const float low, const float high) { return std::uniform_real_distribution<float>(low, high)(random); };
        TroddenMap map;
        const glm::dvec2 start = {-1280.0 * 64.0, 900.0 * 64.0};
        std::vector<glm::dvec2> steps;
        for (uint32_t i = 0; i < 200; ++i) {
            const double t = 0.4 * i;
            steps.push_back(start + glm::dvec2(9.0 * std::sin(0.07 * t), 0.7 * t - 25.0));
            map.walk(steps.back(), any(-1.0f, 1.0f), any(0.0f, 1.0f), 100.0 + t);
        }
        std::memcpy(buffers[2].mapped, map.row(0), buffers[2].size);

        std::vector<GrassInput> inputs(COUNT);
        std::vector<glm::ivec2> texels(COUNT);
        for (uint32_t i = 0; i < COUNT; ++i) {
            // in the middle of a texel the map gives that one alone
            const glm::dvec2 at = steps[i % steps.size()] + glm::dvec2(any(-0.5f, 0.5f), any(-0.5f, 0.5f));
            texels[i] = glm::ivec2(glm::floor(at / TroddenMap::TEXEL));
            const glm::ivec2 chunk = texels[i] >> 8;
            inputs[i] = {.before = any(0, 1), .depth = any(0, 1), .duration = any(60, 690), .age = i % 4 == 0 ? any(0.0f, 0.3f) : any(0.0f, 900.0f), .dice = any(0, 1),
                         .sun = glm::normalize(glm::vec3(any(-1, 1), any(-0.8f, 0.8f), 0.45f)),
                         .temperature = any(-20, 30), .moisture = any(0, 1), .fall = any(0, 1), .cloudy = i % 2 == 0 ? 0.0f : any(0, 1),
                         .chunk = chunk, .local = (glm::vec2(texels[i] - chunk * 256) + 0.5f) * static_cast<float>(TroddenMap::TEXEL)};
        }
        std::memcpy(buffers[0].mapped, inputs.data(), buffers[0].size);
        const struct {
            uint32_t count;
            float time;
        } push = {COUNT, TIME};
        gpu.run(pass, BINDINGS, buffers, &push, sizeof(push), {COUNT / 64, 1, 1});
        const auto *result = static_cast<const GrassOutput *>(buffers[1].mapped);
        uint32_t lying = 0;
        for (uint32_t i = 0; i < COUNT; ++i) {
            const GrassInput &r = inputs[i];
            const Place place = {.name = "grass"};
            const glm::vec3 p = {r.age, r.temperature, r.moisture};
            differences["lying grass"].add(calc::trodden_share(r.before, r.depth, r.duration, r.age, r.dice), result[i].share, place, p, 1e-3f);
            differences["dew and frost of the hour"].add(calc::rime_fall(r.sun), result[i].fall, place, r.sun, 2e-3f);
            const glm::vec2 rime = calc::rime_at(r.temperature, r.moisture, r.fall, r.cloudy);
            differences["dew"].add(rime.x, result[i].dew, place, p, 1e-3f);
            differences["frost"].add(rime.y, result[i].frost, place, p, 1e-3f);
            const glm::ivec2 wrapped = texels[i] & static_cast<int32_t>(TroddenMap::SIDE - 1);
            glm::vec2 way;
            const float there = calc::press_share(map.row(static_cast<uint32_t>(wrapped.y))[wrapped.x], texels[i], TIME, r.dice, way);
            lying += there > 0.1f ? 1 : 0;
            differences["map of the trodden grass"].add(there, result[i].there, place, {r.local.x, 0.0f, r.local.y}, 2e-3f);
            if (there > 0.05f) differences["way it lies"].add(1.0f, glm::dot(way, glm::normalize(result[i].way)), place, {r.local.x, 0.0f, r.local.y}, 1e-3f);
        }
        if (lying < COUNT / 8) throw std::runtime_error("the walk has left no lane to compare");
        for (auto &[name, difference]: differences) difference.finishPlace();
    }
} // namespace
