//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <bit>
#include <cmath>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <glm/glm.hpp>

namespace merutilm::biome {

    /** A tree in sight whose boughs carry snow. */
    struct SnowHost {
        glm::dvec3 position = {};
        float yaw = 0;
        float scale = 1;

        // VegetationMesh::boughs
        std::span<const glm::vec4> boughs = {};

        /** The same tree in every picture. */
        static uint64_t keyOf(const glm::dvec3 &position) {
            const uint64_t x = std::bit_cast<uint64_t>(position.x), z = std::bit_cast<uint64_t>(position.z);
            return x * 0x9E3779B97F4A7C15ull ^ std::rotl(z * 0xC2B2AE3D27D4EB4Full, 31);
        }

        /** Where a bough lets its snow go. */
        [[nodiscard]] glm::dvec3 endOf(const uint32_t bough) const {
            const glm::vec3 p = glm::vec3(boughs[bough]) * scale;
            const float c = std::cos(yaw), s = std::sin(yaw);
            return position + glm::dvec3(c * p.x + s * p.z, p.y, -s * p.x + c * p.z);
        }
    };

    /** Boughs (bits) of the trees (SnowHost::keyOf) that have no snow for a while. */
    using BareBoughs = std::unordered_map<uint64_t, uint32_t>;
} // namespace merutilm::biome
