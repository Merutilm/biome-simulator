//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Paths and warrens: src/terrain/Trails.hpp against shaders/include/trails.glsl.

#pragma once
#include "terrain/Trails.hpp"

namespace {
    /** Points near paths and warrens of a seed. shaders: folder of the compiled shaders */
    void compareTrails(const std::filesystem::path &shaders, const uint32_t seed) {
        constexpr uint32_t POINTS = 1 << 14;
        constexpr std::array<uint32_t, 2> BINDINGS = {0, 1};
        struct Push {
            uint32_t count;
            uint32_t seed;
        };
        HeadlessCompute gpu;
        const HeadlessCompute::Pipeline pass = gpu.createPipeline(shaders / "trails.comp.spv", BINDINGS, sizeof(Push));
        const HeadlessCompute::Buffer inputs = gpu.createBuffer(sizeof(glm::vec2) * POINTS), outputs = gpu.createBuffer(sizeof(glm::vec4) * POINTS);

        // most of the land has no path: half of the points lie where there is one
        std::mt19937 random(seed);
        const auto coordinate = [&random] { return std::uniform_real_distribution(-100000.0f, 100000.0f)(random); };
        std::vector<glm::vec2> points;
        while (points.size() < POINTS) {
            const glm::vec2 xz = {coordinate(), coordinate()};
            if (points.size() % 2 == 0 || calc::trail_at(xz, seed).wear > 0.0f || calc::warren_at(xz, seed) > 0.0f) points.push_back(xz);
        }
        std::memcpy(inputs.mapped, points.data(), inputs.size);
        const Push push = {POINTS, seed};
        gpu.run(pass, BINDINGS, std::array{inputs, outputs}, &push, sizeof(push), {POINTS / 64, 1, 1});
        const auto *result = static_cast<const glm::vec4 *>(outputs.mapped);
        const Place place = {.name = "paths", .seed = seed};
        for (uint32_t i = 0; i < POINTS; ++i) {
            const calc::TrailPoint cpu = calc::trail_at(points[i], seed);
            const glm::vec3 p = {points[i].x, 0, points[i].y};
            const bool found = cpu.wear > 0.01f && result[i].z > 0.01f;

            // the side of a path changes its sign in its middle; far out a coordinate is a multiple of 8 mm
            differences["distance to a path (m)"].add(std::abs(cpu.distance), std::abs(result[i].x), place, p, 0.02f);
            differences["wear of a path"].add(cpu.wear, result[i].z, place, p, 0.01f);
            if (found) differences["width of a path (m)"].add(cpu.half_width, result[i].y, place, p, 0.001f);
            differences["warren"].add(calc::warren_at(points[i], seed), result[i].w, place, p, 0.02f);
        }
        for (auto &[name, difference]: differences) difference.finishPlace();
    }
} // namespace
