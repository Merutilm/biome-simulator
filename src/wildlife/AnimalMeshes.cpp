//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "AnimalMeshes.hpp"

#include <cmath>
#include <functional>

namespace merutilm::biome {

    AnimalMeshes::AnimalMeshes() {
        const std::array<std::function<void()>, 3> builders = {[this] { addDeer(); }, [this] { addBird(); }, [this] { addFish(); }};
        for (size_t i = 0; i < builders.size(); ++i) {
            const auto first = static_cast<uint32_t>(vertices.size());
            builders[i]();
            ranges[i] = {first, static_cast<uint32_t>(vertices.size()) - first};
        }
    }

    void AnimalMeshes::addTube(const std::vector<Ring> &rings, const Part part, const int sides, const float belly) {
        const auto along = [&](const size_t r) {
            const size_t next = std::min(r + 1, rings.size() - 1), last = r == 0 ? 0 : r - 1;
            return glm::normalize(rings[next].centre - rings[last].centre);
        };
        const auto at = [&](const size_t r, const int side) {
            const glm::vec3 way = along(r);

            // across: horizontal, or toward x for a vertical tube
            const glm::vec3 right = glm::normalize(glm::vec3(1.0f, 0.0f, 0.0f) - way * way.x), up = glm::cross(way, right);
            const float angle = 6.2831853f * static_cast<float>(side) / static_cast<float>(sides);
            const float c = std::cos(angle), s = std::sin(angle);
            const Ring &ring = rings[r];
            const size_t next = std::min(r + 1, rings.size() - 1), last = r == 0 ? 0 : r - 1;

            // the normal leans back where the tube gets thinner
            const float length = glm::distance(rings[next].centre, rings[last].centre);
            const float thinner = (rings[last].wide + rings[last].high - rings[next].wide - rings[next].high) * 0.5f / std::max(length, 1e-4f);
            const glm::vec3 out = glm::normalize(right * c * ring.high + up * s * ring.wide);
            const float below = belly * glm::smoothstep(0.1f, 0.75f, -out.y);
            return AnimalVertex{.position = ring.centre + right * c * ring.wide + up * s * ring.high,
                                .part = static_cast<uint32_t>(part),
                                .normal = glm::normalize(out + way * thinner),
                                .shade = std::abs(ring.shade) > below ? ring.shade : below};
        };
        for (size_t r = 0; r + 1 < rings.size(); ++r) {
            for (int side = 0; side < sides; ++side) {
                const AnimalVertex a = at(r, side), b = at(r, side + 1), c = at(r + 1, side + 1), d = at(r + 1, side);
                for (const AnimalVertex &v: {a, b, c, a, c, d}) vertices.push_back(v);
            }
        }
    }

    void AnimalMeshes::addFan(const std::vector<glm::vec3> &outline, const Part part, const float shade, const float tipShade) {
        const glm::vec3 n = glm::normalize(glm::cross(outline[1] - outline[0], outline[2] - outline[0]));
        for (size_t i = 1; i + 1 < outline.size(); ++i) {
            vertices.push_back({outline[0], static_cast<uint32_t>(part), n, shade});
            vertices.push_back({outline[i], static_cast<uint32_t>(part), n, tipShade});
            vertices.push_back({outline[i + 1], static_cast<uint32_t>(part), n, tipShade});
        }
    }

    void AnimalMeshes::addDeer() {
        // from the rump to the chest
        addTube({{{0, 0.90f, -0.62f}, 0.03f, 0.04f, 0.5f},
                 {{0, 0.87f, -0.57f}, 0.11f, 0.13f, 0.5f},
                 {{0, 0.84f, -0.42f}, 0.165f, 0.195f},
                 {{0, 0.82f, -0.20f}, 0.165f, 0.185f},
                 {{0, 0.80f, 0.05f}, 0.170f, 0.205f},
                 {{0, 0.81f, 0.25f}, 0.160f, 0.215f},
                 {{0, 0.86f, 0.40f}, 0.115f, 0.175f},
                 {{0, 0.90f, 0.50f}, 0.03f, 0.05f}},
                Part::BODY, 12, 0.55f);
        addTube({{{0, 0.93f, -0.60f}, 0.03f, 0.022f, 0.3f}, {{0, 0.87f, -0.68f}, 0.032f, 0.02f, 0.8f}, {{0, 0.78f, -0.71f}, 0.006f, 0.006f, 0.9f}}, Part::BODY, 6);

        // the neck rises to the front, the head hangs on its end
        addTube({{{0, 0.88f, 0.34f}, 0.095f, 0.150f},
                 {{0, 1.00f, 0.46f}, 0.075f, 0.115f},
                 {{0, 1.14f, 0.55f}, 0.060f, 0.085f},
                 {{0, 1.27f, 0.61f}, 0.055f, 0.070f},
                 {{0, 1.33f, 0.64f}, 0.045f, 0.055f}},
                Part::NECK, 10, 0.35f);
        addTube({{{0, 1.35f, 0.57f}, 0.03f, 0.035f},
                 {{0, 1.35f, 0.63f}, 0.062f, 0.070f},
                 {{0, 1.33f, 0.71f}, 0.060f, 0.066f},
                 {{0, 1.295f, 0.80f}, 0.040f, 0.045f},
                 {{0, 1.265f, 0.89f}, 0.030f, 0.034f, -0.4f},
                 {{0, 1.250f, 0.94f}, 0.022f, 0.025f, -0.9f},
                 {{0, 1.245f, 0.95f}, 0.004f, 0.005f, -0.9f}},
                Part::HEAD, 10, 0.4f);
        for (const float side: {-1.0f, 1.0f}) {
            // ears and eyes
            addTube({{{side * 0.045f, 1.39f, 0.61f}, 0.012f, 0.012f}, {{side * 0.105f, 1.43f, 0.59f}, 0.018f, 0.034f, -0.3f}, {{side * 0.165f, 1.455f, 0.575f}, 0.002f, 0.004f, -0.5f}},
                    Part::HEAD, 6);
            addTube({{{side * 0.046f, 1.352f, 0.715f}, 0.010f, 0.010f, -1.0f}, {{side * 0.063f, 1.354f, 0.722f}, 0.009f, 0.009f, -1.0f}, {{side * 0.066f, 1.355f, 0.724f}, 0.001f, 0.001f, -1.0f}},
                    Part::HEAD, 6);

            // antlers: a bent beam with three points
            const std::array<glm::vec3, 5> beam = {glm::vec3(side * 0.030f, 1.40f, 0.62f), {side * 0.085f, 1.52f, 0.55f}, {side * 0.170f, 1.65f, 0.51f},
                                                   {side * 0.200f, 1.79f, 0.55f}, {side * 0.175f, 1.90f, 0.62f}};
            addTube({{beam[0], 0.014f, 0.014f, 0.35f}, {beam[1], 0.012f, 0.012f, 0.35f}, {beam[2], 0.010f, 0.010f, 0.4f}, {beam[3], 0.008f, 0.008f, 0.5f}, {beam[4], 0.002f, 0.002f, 0.6f}},
                    Part::ANTLER, 5);
            addTube({{beam[1], 0.009f, 0.009f, 0.35f}, {beam[1] + glm::vec3(side * 0.01f, 0.05f, 0.12f), 0.002f, 0.002f, 0.6f}}, Part::ANTLER, 5);
            addTube({{beam[2], 0.008f, 0.008f, 0.4f}, {beam[2] + glm::vec3(side * 0.02f, 0.10f, 0.11f), 0.002f, 0.002f, 0.6f}}, Part::ANTLER, 5);
            addTube({{beam[3], 0.007f, 0.007f, 0.5f}, {beam[3] + glm::vec3(side * 0.07f, 0.10f, -0.03f), 0.002f, 0.002f, 0.6f}}, Part::ANTLER, 5);

            // legs in front and behind, from the hip down to the hoof
            addTube({{{side * 0.085f, 0.82f, 0.29f}, 0.082f, 0.125f},
                     {{side * 0.095f, 0.63f, 0.31f}, 0.050f, 0.072f},
                     {{side * 0.095f, 0.45f, 0.31f}, 0.029f, 0.034f},
                     {{side * 0.095f, 0.40f, 0.315f}, 0.029f, 0.034f},
                     {{side * 0.095f, 0.22f, 0.305f}, 0.018f, 0.020f},
                     {{side * 0.095f, 0.09f, 0.305f}, 0.021f, 0.024f},
                     {{side * 0.095f, 0.045f, 0.32f}, 0.022f, 0.026f, -0.8f},
                     {{side * 0.095f, 0.0f, 0.335f}, 0.026f, 0.036f, -0.95f}},
                    Part::LEG, 7);
            addTube({{{side * 0.085f, 0.86f, -0.40f}, 0.092f, 0.165f},
                     {{side * 0.100f, 0.67f, -0.38f}, 0.066f, 0.118f},
                     {{side * 0.100f, 0.50f, -0.44f}, 0.033f, 0.045f},
                     {{side * 0.100f, 0.42f, -0.50f}, 0.026f, 0.035f},
                     {{side * 0.100f, 0.24f, -0.475f}, 0.019f, 0.021f},
                     {{side * 0.100f, 0.09f, -0.455f}, 0.021f, 0.024f},
                     {{side * 0.100f, 0.045f, -0.44f}, 0.022f, 0.026f, -0.8f},
                     {{side * 0.100f, 0.0f, -0.425f}, 0.026f, 0.036f, -0.95f}},
                    Part::LEG, 7);
        }
    }

    void AnimalMeshes::addBird() {
        // 1 m from wing to wing
        addTube({{{0, 0.0f, -0.17f}, 0.012f, 0.010f},
                 {{0, 0.0f, -0.10f}, 0.034f, 0.030f},
                 {{0, 0.0f, 0.0f}, 0.052f, 0.050f},
                 {{0, 0.003f, 0.09f}, 0.044f, 0.044f},
                 {{0, 0.014f, 0.15f}, 0.027f, 0.028f},
                 {{0, 0.020f, 0.19f}, 0.029f, 0.030f},
                 {{0, 0.018f, 0.225f}, 0.012f, 0.012f, -0.6f},
                 {{0, 0.012f, 0.26f}, 0.002f, 0.002f, -0.9f}},
                Part::BODY, 8, 0.35f);
        addFan({{0, 0.002f, -0.13f}, {-0.055f, 0.0f, -0.27f}, {-0.02f, 0.002f, -0.285f}, {0.02f, 0.002f, -0.285f}, {0.055f, 0.0f, -0.27f}}, Part::TAIL, 0.0f, -0.2f);
        for (const float side: {-1.0f, 1.0f}) {
            // the arm, the hand and the spread feathers of the tip
            const std::vector<glm::vec3> front = {{side * 0.035f, 0.012f, 0.085f}, {side * 0.13f, 0.020f, 0.125f}, {side * 0.22f, 0.022f, 0.120f},
                                                  {side * 0.34f, 0.018f, 0.075f}, {side * 0.44f, 0.012f, 0.015f}, {side * 0.50f, 0.008f, -0.055f}};
            const std::vector<glm::vec3> back = {{side * 0.035f, 0.004f, -0.075f}, {side * 0.13f, 0.006f, -0.070f}, {side * 0.22f, 0.006f, -0.055f},
                                                 {side * 0.34f, 0.006f, -0.060f}, {side * 0.44f, 0.006f, -0.070f}, {side * 0.49f, 0.006f, -0.085f}};
            for (size_t i = 0; i + 1 < front.size(); ++i) {
                const float dark = i < 3 ? 0.0f : -0.35f * static_cast<float>(i - 2);
                addFan({front[i], front[i + 1], back[i + 1], back[i]}, Part::WING, dark, dark);
            }
        }
    }

    void AnimalMeshes::addFish() {
        // 1 m from the mouth to the tail
        addTube({{{0, 0.0f, 0.50f}, 0.008f, 0.012f},
                 {{0, 0.0f, 0.44f}, 0.036f, 0.055f},
                 {{0, 0.0f, 0.30f}, 0.066f, 0.120f},
                 {{0, 0.0f, 0.10f}, 0.072f, 0.150f},
                 {{0, 0.0f, -0.12f}, 0.050f, 0.110f},
                 {{0, 0.0f, -0.28f}, 0.024f, 0.050f},
                 {{0, 0.0f, -0.36f}, 0.012f, 0.032f}},
                Part::TAIL, 10, 0.8f);
        addFan({{0, 0.0f, -0.34f}, {0, 0.13f, -0.50f}, {0, 0.05f, -0.45f}, {0, 0.0f, -0.43f}, {0, -0.05f, -0.45f}, {0, -0.13f, -0.50f}}, Part::TAIL, -0.1f, -0.3f);
        addFan({{0, 0.13f, 0.20f}, {0, 0.21f, 0.10f}, {0, 0.19f, -0.05f}, {0, 0.10f, -0.14f}}, Part::TAIL, -0.1f, -0.3f);
        addFan({{0, -0.10f, -0.05f}, {0, -0.16f, -0.13f}, {0, -0.07f, -0.20f}}, Part::TAIL, -0.1f, -0.3f);
        for (const float side: {-1.0f, 1.0f}) {
            addFan({{side * 0.062f, -0.03f, 0.24f}, {side * 0.14f, -0.07f, 0.14f}, {side * 0.10f, -0.08f, 0.09f}}, Part::TAIL, 0.0f, -0.2f);
            addTube({{{side * 0.040f, 0.035f, 0.40f}, 0.014f, 0.014f, -1.0f}, {{side * 0.054f, 0.036f, 0.402f}, 0.010f, 0.010f, -1.0f}}, Part::TAIL, 6);
        }
    }
} // namespace merutilm::biome
