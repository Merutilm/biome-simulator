//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// What the generators of the vegetation meshes share.

#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <random>
#include <vector>
#include "TreeGenerator.hpp"

namespace merutilm::biome::mesh {

    constexpr float PI = std::numbers::pi_v<float>;

    // ---------------- packing ----------------

    inline uint32_t packNormal(glm::vec3 n) {
        n /= std::abs(n.x) + std::abs(n.y) + std::abs(n.z) + 1e-9f;
        glm::vec2 e = n.z >= 0 ? glm::vec2(n.x, n.y)
                               : (1.0f - glm::abs(glm::vec2(n.y, n.x))) *
                                         glm::vec2(n.x >= 0 ? 1.0f : -1.0f, n.y >= 0 ? 1.0f : -1.0f);
        auto snorm8 = [](const float v) {
            return static_cast<uint32_t>(static_cast<int32_t>(std::lround(std::clamp(v, -1.0f, 1.0f) * 127.0f)) & 0xFF);
        };
        return snorm8(e.x) | snorm8(e.y) << 8;
    }

    /**
     * The levels (31, 31, 15 of the square root) around a colour whose hue is nearest to it: plain rounding turns the
     * lighter and darker rings of one trunk pink or green.
     */
    inline glm::uvec3 colorLevels(const glm::vec3 c) {
        constexpr glm::vec3 STEPS = {31.0f, 31.0f, 15.0f};
        const float brightness = c.r + c.g + c.b + 1e-4f;
        const glm::vec3 first = glm::floor(glm::sqrt(c) * STEPS);
        glm::vec3 best = first;
        float least = 1e9f;
        for (uint32_t k = 0; k < 8; ++k) {
            const glm::vec3 levels = glm::min(first + glm::vec3(k & 1, k >> 1 & 1, k >> 2), STEPS);
            const glm::vec3 there = levels * levels / (STEPS * STEPS);
            const float other = there.r + there.g + there.b + 1e-4f;
            const glm::vec3 hue = there / other - c / brightness;
            const float light = other / brightness - 1.0f;
            const float error = glm::dot(hue, hue) + 0.02f * light * light;
            if (error < least) {
                least = error;
                best = levels;
            }
        }
        return {best};
    }

    inline uint32_t packAlbedo(const glm::vec3 c, VegetationMaterial material) {
        // gamma 2: more precision in dark colours
        const glm::vec3 clamped = glm::clamp(c, 0.0f, 1.0f);
        const glm::uvec3 levels = material == VegetationMaterial::LEAF ? glm::uvec3(glm::round(glm::sqrt(clamped) * 31.0f)) : colorLevels(clamped);

        // leaves: blue follows green in the shader; the 4 bits hold card corner / variant (default 3 = no card)
        const uint32_t b = material == VegetationMaterial::LEAF ? 12u : levels.b;
        return (levels.r | levels.g << 5 | b << 10) << 16 | static_cast<uint32_t>(material) << 30;
    }

    struct MeshBuilder {
        VegetationMesh mesh;

        uint32_t vertex(const glm::vec3 p, const glm::vec3 n, const glm::vec3 color, const VegetationMaterial m) {
            mesh.vertices.push_back({p, packNormal(glm::normalize(n)) | packAlbedo(color, m)});
            mesh.height = std::max(mesh.height, p.y);
            mesh.radius = std::max(mesh.radius, glm::length(glm::vec2(p.x, p.z)));
            return static_cast<uint32_t>(mesh.vertices.size() - 1);
        }

        /** Leaf-card vertex: the 4 blue bits carry the card corner (0-1) and texture variant (2-3, 3 = none). */
        uint32_t leafVertex(const glm::vec3 p, const glm::vec3 n, const glm::vec3 color, const uint32_t corner,
                            const uint32_t variant) {
            const uint32_t i = vertex(p, n, color, VegetationMaterial::LEAF);
            mesh.vertices[i].packed = (mesh.vertices[i].packed & ~(15u << 26)) | ((corner | variant << 2) & 15u) << 26;
            return i;
        }

        void triangle(const uint32_t a, const uint32_t b, const uint32_t c) {
            mesh.indices.insert(mesh.indices.end(), {a, b, c});
        }
    };

    // ---------------- deterministic random ----------------

    struct Rng {
        std::mt19937 engine;

        explicit Rng(const uint32_t seed) : engine(seed) {}

        float uniform(const float lo = 0, const float hi = 1) {
            return std::uniform_real_distribution<float>(lo, hi)(engine);
        }

        glm::vec3 unitVector() {
            const float z = uniform(-1, 1), a = uniform(0, 2 * PI), r = std::sqrt(1 - z * z);
            return {r * std::cos(a), z, r * std::sin(a)};
        }
    };

    inline uint32_t seedOf(const uint32_t world, const uint32_t species, const uint32_t variant) {
        uint32_t h = world * 0x9E3779B1u ^ species * 0x85EBCA77u ^ variant * 0xC2B2AE3Du;
        h ^= h >> 15;
        h *= 0x2C1B3C6Du;
        h ^= h >> 12;
        return h;
    }

    inline glm::vec3 anyPerpendicular(const glm::vec3 d) {
        const glm::vec3 a = std::abs(d.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0);
        return glm::normalize(glm::cross(d, a));
    }

    // ---------------- skeleton ----------------

    struct Node {
        glm::vec3 position;
        int32_t parent;
        std::vector<int32_t> children;
        float radius = 0;

        // the limb broke off here
        bool broken = false;
    };

    struct Skeleton {
        std::vector<Node> nodes;

        int32_t add(const glm::vec3 p, const int32_t parent) {
            nodes.push_back({p, parent, {}, 0});
            const int32_t i = static_cast<int32_t>(nodes.size() - 1);
            if (parent >= 0) nodes[parent].children.push_back(i);
            return i;
        }

        /** Pipe model from the tips down. */
        void computeRadii(const float tip, const float exponent) {
            for (int32_t i = static_cast<int32_t>(nodes.size()) - 1; i >= 0; --i) {
                Node &n = nodes[i];
                if (n.children.empty()) {
                    n.radius = tip;
                } else {
                    float sum = 0;
                    for (const int32_t c: n.children) sum += std::pow(nodes[c].radius, exponent);
                    n.radius = std::pow(sum, 1.0f / exponent);
                }
            }
        }

        /**
         * The pipe model only knows the number of tips, so tall trees with a small crown got a pole for a trunk.
         * Raises the root to minRoot; the branches follow by a power law and nodes up to `fixed` (the leaf
         * carriers) keep their radius, so the crown stays the same. Trunks that are thick enough do not change.
         */
        void thickenTrunk(const float minRoot, float fixed) {
            const float root = nodes[0].radius;
            if (root >= minRoot) return;
            fixed = std::min(fixed, root * 0.5f);
            const float power = std::log(minRoot / root) / std::log(root / fixed);
            for (Node &n: nodes) n.radius *= std::pow(std::max(n.radius / fixed, 1.0f), power);
        }
    };
} // namespace merutilm::biome::mesh
