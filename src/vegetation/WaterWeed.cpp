//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "WaterWeed.hpp"

#include <array>
#include <cmath>
#include <utility>
#include "MeshBuilder.hpp"

namespace merutilm::biome {

    VegetationMesh generateWaterWeed(const uint32_t seed, const uint32_t form) {
        const bool feathery = form >= 2;

        // the triangles of a tuft: ribbons bend in two places, stems with leaflets in one
        const uint32_t strands = feathery ? 5 : 3, joints = feathery ? 1 : 2;

        // MeshBuilder::leafVertex: bit 0: the tip, bit 1: leaflets
        const uint32_t kind = feathery ? 2 : 0;
        const glm::vec3 foot = feathery ? glm::vec3(0.06f, 0.08f, 0.03f) : glm::vec3(0.05f, 0.09f, 0.03f);
        const glm::vec3 tip = feathery ? glm::vec3(0.15f, 0.19f, 0.06f) : glm::vec3(0.13f, 0.24f, 0.06f);
        mesh::Rng rng(seed);
        mesh::MeshBuilder mb;
        for (uint32_t s = 0; s < strands; ++s) {
            const float yaw = (static_cast<float>(s) + rng.uniform(-0.4f, 0.4f)) * 6.2831853f / static_cast<float>(strands);
            const glm::vec3 out = {std::cos(yaw), 0, std::sin(yaw)};

            // most of them turn their width to the sky when they lie in the current
            const float turned = yaw * 0.3f + rng.uniform(-0.7f, 0.7f);
            const glm::vec3 side = {std::cos(turned), 0, std::sin(turned)};
            const glm::vec3 root = out * rng.uniform(0.02f, 0.16f);
            const float height = s == 0 ? 1.0f : rng.uniform(0.55f, 0.95f), lean = rng.uniform(0.03f, 0.20f);
            const float width = feathery ? rng.uniform(0.045f, 0.065f) : rng.uniform(0.013f, 0.021f);
            const glm::vec3 n = glm::normalize(glm::vec3(0, 0.8f, 0) + 0.4f * glm::cross(side, glm::vec3(0, 1, 0)));
            const auto at = [&](const float share) {
                return root + glm::vec3(0, height * share, 0) + out * (lean * height * share * share) + side * (0.05f * std::sin(5.0f * share + yaw));
            };
            std::array<uint32_t, 2> below{};
            for (uint32_t j = 0; j <= joints; ++j) {
                const float share = feathery ? 0.6f * static_cast<float>(j) : 0.4f * static_cast<float>(j);
                const float half = width * (feathery && j == 0 ? 0.35f : 1.0f);
                const glm::vec3 color = glm::mix(foot, tip, share);
                const uint32_t left = mb.leafVertex(at(share) - side * half, n, color, j == 0 ? 0 : 2, kind);
                const uint32_t right = mb.leafVertex(at(share) + side * half, n, color, j == 0 ? 1 : 3, kind);
                if (j > 0) {
                    mb.triangle(below[0], below[1], right);
                    mb.triangle(below[0], right, left);
                }
                below = {left, right};
            }
            mb.triangle(below[0], below[1], mb.leafVertex(at(1.0f), n, tip, 0, kind | 1));
        }
        return std::move(mb.mesh);
    }
} // namespace merutilm::biome
