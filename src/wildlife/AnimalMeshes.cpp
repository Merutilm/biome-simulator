//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "AnimalMeshes.hpp"

#include <cmath>
#include <cstdint>
#include <functional>

namespace merutilm::biome {

    AnimalMeshes::AnimalMeshes() {
        const std::array<std::function<void()>, ANIMAL_KINDS> builders = {[this] { addBird(); },     [this] { addFish(); },      [this] { addButterfly(false); },
                                                                          [this] { addBee(); },      [this] { addDragonfly(); }, [this] { addButterfly(true); }};
        for (size_t i = 0; i < builders.size(); ++i) {
            const auto first = static_cast<uint32_t>(vertices.size());
            builders[i]();
            ranges[i] = {first, static_cast<uint32_t>(vertices.size()) - first};
        }
    }

    void AnimalMeshes::addTube(const std::vector<Ring> &rings, const Part part, const uint32_t sides, const float belly) {
        const auto along = [&](const size_t r) {
            const size_t next = std::min(r + 1, rings.size() - 1), last = r == 0 ? 0 : r - 1;
            return glm::normalize(rings[next].centre - rings[last].centre);
        };
        const auto at = [&](const size_t r, const uint32_t side) {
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
            for (uint32_t side = 0; side < sides; ++side) {
                const AnimalVertex a = at(r, side), b = at(r, side + 1), c = at(r + 1, side + 1), d = at(r + 1, side);
                for (const AnimalVertex &v: {a, b, c, a, c, d}) vertices.push_back(v);
            }
        }
    }

    void AnimalMeshes::addFan(const std::vector<glm::vec3> &outline, const Part part, const float shade, const float tipShade) {
        glm::vec3 n = glm::normalize(glm::cross(outline[1] - outline[0], outline[2] - outline[0]));

        // the upper side of a wing
        if (n.y < -0.3f) n = -n;
        for (size_t i = 1; i + 1 < outline.size(); ++i) {
            vertices.push_back({outline[0], static_cast<uint32_t>(part), n, shade});
            vertices.push_back({outline[i], static_cast<uint32_t>(part), n, tipShade});
            vertices.push_back({outline[i + 1], static_cast<uint32_t>(part), n, tipShade});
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

    void AnimalMeshes::addButterfly(const bool moth) {
        const float thick = moth ? 1.7f : 1.0f;
        addTube({{{0, 0.0f, -0.25f}, 0.004f, 0.004f},
                 {{0, 0.0f, -0.16f}, 0.020f * thick, 0.020f * thick},
                 {{0, 0.0f, -0.04f}, 0.024f * thick, 0.024f * thick},
                 {{0, 0.004f, 0.02f}, 0.018f * thick, 0.018f * thick},
                 {{0, 0.006f, 0.08f}, 0.030f * thick, 0.032f * thick},
                 {{0, 0.004f, 0.13f}, 0.018f * thick, 0.018f * thick},
                 {{0, 0.002f, 0.16f}, 0.021f * thick, 0.021f * thick},
                 {{0, 0.0f, 0.185f}, 0.004f, 0.004f}},
                Part::BODY, 5);
        for (const float side: {-1.0f, 1.0f}) {
            // feelers with a knob at their end
            addFan({{side * 0.010f, 0.012f, 0.175f}, {side * 0.105f, 0.055f, 0.335f}, {side * 0.112f, 0.055f, 0.322f}}, Part::BODY, 0.0f, 0.0f);

            // from the root to the tip, along the outer edge and back
            std::vector<glm::vec3> fore = {{0.015f, 0.0f, 0.075f}, {0.17f, 0.0f, 0.19f}, {0.33f, 0.0f, 0.275f}, {0.455f, 0.0f, 0.300f}, {0.500f, 0.0f, 0.265f},
                                           {0.485f, 0.0f, 0.19f}, {0.445f, 0.0f, 0.10f}, {0.405f, 0.0f, 0.015f}, {0.355f, 0.0f, -0.035f}, {0.18f, 0.0f, -0.015f}};
            std::vector<glm::vec3> hind = {{0.015f, 0.0f, 0.03f}, {0.20f, -0.004f, 0.045f}, {0.355f, -0.004f, 0.01f}, {0.415f, -0.004f, -0.075f}, {0.405f, -0.004f, -0.175f},
                                           {0.345f, -0.004f, -0.265f}, {0.255f, -0.004f, -0.325f}, {0.155f, -0.004f, -0.315f}, {0.075f, -0.004f, -0.225f}, {0.03f, -0.004f, -0.10f}};
            for (std::vector<glm::vec3> *wing: {&fore, &hind}) {
                for (glm::vec3 &p: *wing) {
                    // the wings of a moth are swept back over its body
                    if (moth) p = {0.98f * p.x, p.y, 0.82f * p.z - 0.42f * p.x * p.x - (wing == &fore ? 0.10f * p.x : 0.0f)};
                    p.x *= side;
                }
            }
            addFan(hind, Part::HIND_WING, 0.0f, 1.0f);
            addFan(fore, Part::WING, 0.0f, 1.0f);
        }
    }

    void AnimalMeshes::addBee() {
        addTube({{{0, -0.10f, -0.52f}, 0.010f, 0.010f},
                 {{0, -0.07f, -0.42f}, 0.090f, 0.085f},
                 {{0, -0.02f, -0.24f}, 0.150f, 0.145f},
                 {{0, 0.02f, -0.06f}, 0.135f, 0.130f},
                 {{0, 0.03f, 0.02f}, 0.060f, 0.060f},
                 {{0, 0.04f, 0.12f}, 0.155f, 0.155f},
                 {{0, 0.03f, 0.24f}, 0.120f, 0.120f},
                 {{0, 0.00f, 0.30f}, 0.055f, 0.055f},
                 {{0, -0.03f, 0.37f}, 0.105f, 0.085f},
                 {{0, -0.05f, 0.46f}, 0.030f, 0.030f}},
                Part::BODY, 7);
        for (const float side: {-1.0f, 1.0f}) {
            // too fast to be seen: all places where a wing is in one beat
            for (const float up: {-0.35f, 0.25f, 0.8f}) {
                const float c = std::cos(up), s = std::sin(up);
                std::vector<glm::vec3> wing = {{0.08f, 0.12f, 0.16f}, {0.42f, 0.0f, 0.24f}, {0.66f, 0.0f, 0.15f}, {0.70f, 0.0f, 0.04f}, {0.55f, 0.0f, -0.05f}, {0.30f, 0.0f, 0.00f}};
                for (size_t i = 1; i < wing.size(); ++i) wing[i] = {wing[i].x * c, 0.12f + wing[i].x * s, wing[i].z};
                for (glm::vec3 &p: wing) p.x *= side;
                addFan(wing, Part::WING, 0.0f, 1.0f);
            }

            // hind legs hang down
            addFan({{side * 0.08f, -0.06f, 0.05f}, {side * 0.16f, -0.22f, -0.10f}, {side * 0.13f, -0.24f, -0.12f}}, Part::BODY, 0.0f, 0.0f);
        }
    }

    void AnimalMeshes::addDragonfly() {
        addTube({{{0, -0.015f, -0.60f}, 0.010f, 0.010f},
                 {{0, -0.010f, -0.52f}, 0.022f, 0.018f},
                 {{0, 0.0f, -0.30f}, 0.016f, 0.016f},
                 {{0, 0.01f, -0.06f}, 0.022f, 0.024f},
                 {{0, 0.02f, 0.04f}, 0.055f, 0.070f},
                 {{0, 0.02f, 0.16f}, 0.060f, 0.075f},
                 {{0, 0.015f, 0.25f}, 0.022f, 0.024f},
                 {{0, 0.015f, 0.30f}, 0.070f, 0.052f},
                 {{0, 0.010f, 0.37f}, 0.050f, 0.040f},
                 {{0, 0.0f, 0.40f}, 0.006f, 0.006f}},
                Part::BODY, 7);
        for (const float side: {-1.0f, 1.0f}) {
            std::vector<glm::vec3> fore = {{0.03f, 0.085f, 0.17f}, {0.30f, 0.085f, 0.215f}, {0.56f, 0.085f, 0.225f}, {0.66f, 0.085f, 0.20f}, {0.67f, 0.085f, 0.16f}, {0.55f, 0.085f, 0.11f}, {0.28f, 0.085f, 0.10f}};
            std::vector<glm::vec3> hind = {{0.03f, 0.080f, 0.06f}, {0.30f, 0.080f, 0.065f}, {0.54f, 0.080f, 0.045f}, {0.63f, 0.080f, 0.01f}, {0.62f, 0.080f, -0.04f}, {0.46f, 0.080f, -0.10f}, {0.20f, 0.080f, -0.10f}, {0.06f, 0.080f, -0.04f}};
            for (std::vector<glm::vec3> *wing: {&fore, &hind}) {
                for (glm::vec3 &p: *wing) p.x *= side;
            }
            addFan(hind, Part::HIND_WING, 0.0f, 1.0f);
            addFan(fore, Part::WING, 0.0f, 1.0f);
        }
    }
} // namespace merutilm::biome
