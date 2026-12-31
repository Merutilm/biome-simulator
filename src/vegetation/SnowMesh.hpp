//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// The cushions of snow on boughs, branches, stones and logs (VegetationLibrary::SNOW_SLOT). vegetation.vert lets them sink
// by the thickness that stands in the colour of their vertices.

#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <vector>
#include "MeshBuilder.hpp"

namespace merutilm::biome::mesh {

    static constexpr uint32_t SNOW_TRIANGLES = 2400;

    // m: the thickest cushion (31 in the colour)
    static constexpr float SNOW_THICKEST = 0.16f;

    // boughs that can let their snow fall (SnowFalls); a vertex of anything else says NO_BOUGH
    static constexpr uint32_t SNOW_BOUGHS = 16;
    static constexpr uint32_t NO_BOUGH = 31;

    /** Puts cushions onto a mesh, as many as its limit of triangles allows. */
    class SnowBuilder {
        MeshBuilder &mb;
        Rng &rng;

    public:
        /** A way along the top of a branch. */
        using Way = std::vector<glm::vec3>;

        SnowBuilder(MeshBuilder &mb, Rng &rng) : mb(mb), rng(rng) {}

        /**
         * A lump along a way with rounded ends. half: half of its width (m), high: thickness in the middle (m), across: vertices
         * from one side to the other (3 or 5), stations: along it.
         */
        void addLump(const Way &way, const float from, const float to, const float half, const float high, const uint32_t across,
                     const uint32_t stations, const uint32_t bough) {
            if (mb.mesh.triangles() + 2 * (across - 1) * (stations - 1) > SNOW_TRIANGLES) return;
            const float middle = static_cast<float>(across - 1) * 0.5f;
            const float lean = rng.uniform(-0.3f, 0.3f);
            std::vector<glm::vec3> positions, normals;
            std::vector<float> thickness;
            for (uint32_t k = 0; k < stations; ++k) {
                const float t = static_cast<float>(k) / static_cast<float>(stations - 1);

                // steep at the ends like at the sides
                const float body = std::sqrt(std::max(1.0f - std::pow(std::abs(2.0f * t - 1.0f), 2.5f), 0.0f));
                const glm::vec3 at = along(way, glm::mix(from, to, t));
                const glm::vec3 dir = along(way, glm::mix(from, to, t) + 0.05f) - along(way, glm::mix(from, to, t) - 0.05f);
                const glm::vec3 side = glm::normalize(glm::cross(dir, glm::vec3(0, 1, 0)) + glm::vec3(1e-5f, 0, 0));
                const float wide = half * (0.25f + 0.75f * body) * rng.uniform(0.8f, 1.2f), tall = high * body * rng.uniform(0.8f, 1.15f);
                for (uint32_t j = 0; j < across; ++j) {
                    float u = (static_cast<float>(j) - middle) / middle;
                    const float round = std::sqrt(std::max(1.0f - u * u, 0.0f)) * (1.0f + lean * u);

                    // a ragged rim
                    u *= round > 0.0f ? 1.0f : rng.uniform(0.7f, 1.3f);

                    // the rim hangs a little over the sides
                    positions.push_back(at + side * (u * wide) + glm::vec3(0, tall * round - 0.12f * half * std::abs(u), 0));
                    thickness.push_back(tall * round);
                }
            }
            addSurface(positions, thickness, across, stations, bough);
        }

        /** Cushions along the branches that are thick enough and not too steep, broken into pieces. */
        void addBranches(const Skeleton &sk, const float leastRadius) {
            for (const std::vector<int32_t> &chain: chainsOf(sk)) {
                const float radius = sk.nodes[chain[1]].radius;
                if (radius < leastRadius || chain.size() < 3) continue;
                Way way;
                for (size_t k = 1; k < chain.size() && sk.nodes[chain[k]].radius >= 0.6f * leastRadius; ++k) {
                    const Node &node = sk.nodes[chain[k]];
                    const glm::vec3 dir = glm::normalize(node.position - sk.nodes[chain[k - 1]].position);
                    if (std::abs(dir.y) < 0.75f) way.push_back(node.position + glm::vec3(0, 0.8f * node.radius, 0));
                    else flush(way, radius);
                }
                flush(way, radius);
            }
        }

        /** Lumps on the outer part of the boughs of a conifer, the lowest first. boughs: ends of the ones that can shed them (xyz, w: m wide) */
        void addBoughs(const Skeleton &sk, std::vector<glm::vec4> &boughs) {
            constexpr float TRUNK = 0.05f;
            std::vector<Way> ways;
            std::vector<Way> twigs;
            for (const std::vector<int32_t> &chain: chainsOf(sk)) {
                const glm::vec3 root = sk.nodes[chain[0]].position, first = sk.nodes[chain[1]].position;
                if (std::hypot(first.x, first.z) < TRUNK) continue;
                Way way;

                // on the needles, not on the wood between them
                for (const int32_t i: chain) way.push_back(sk.nodes[i].position + glm::vec3(0, 0.02f, 0));
                (std::hypot(root.x, root.z) > TRUNK ? twigs : ways).push_back(std::move(way));
            }
            const auto height = [](const Way &way) { return way.front().y; };
            std::ranges::sort(ways, {}, height);
            std::ranges::sort(twigs, {}, height);

            // of the boughs over the head of a walker, all around the trunk
            const auto low = static_cast<size_t>(std::ranges::count_if(ways, [](const Way &way) { return way.front().y < 6.0f; }));
            const size_t every = std::max<size_t>(low / SNOW_BOUGHS, 1);
            for (size_t i = 0; i < ways.size() && mb.mesh.triangles() < SNOW_TRIANGLES * 3 / 4; ++i) {
                const Way &way = ways[i];
                const float length = lengthOf(way);
                const bool near = way.front().y < 7.0f;
                const bool sheds = i < low && i % every == every / 2 && boughs.size() < SNOW_BOUGHS;
                const uint32_t bough = sheds ? static_cast<uint32_t>(boughs.size()) : NO_BOUGH;
                float from = length * rng.uniform(0.22f, 0.40f);
                while (from < length - 0.15f) {
                    const float to = std::min(from + rng.uniform(0.4f, 1.0f), length + 0.03f), half = rng.uniform(0.045f, 0.085f);
                    addLump(way, from, to, half, 0.75f * half + 0.02f, 3, near ? 5 : 4, bough);
                    from = to + rng.uniform(0.05f, 0.35f);
                }
                if (sheds) boughs.emplace_back(along(way, 0.7f * length), std::min(0.10f + 0.045f * length, 0.24f));
            }

            // and on some of the twigs, as far as the limit goes
            for (const Way &way: twigs) {
                const float half = rng.uniform(0.035f, 0.065f);
                if (rng.uniform() < 0.4f) addLump(way, 0.08f, lengthOf(way) + 0.05f, half, 0.75f * half + 0.02f, 3, 4, NO_BOUGH);
            }
        }

        /** Raises what faces up on a stone or a log. thick: m */
        void addTops(const VegetationMesh &host, const float thick) {
            constexpr uint32_t NONE = 0xFFFFFFFFu;
            std::vector<uint32_t> index(host.vertices.size(), NONE);
            std::vector<glm::vec3> normals(host.vertices.size());
            for (size_t i = 0; i < host.vertices.size(); ++i) normals[i] = unpackNormal(host.vertices[i].packed);
            const auto copy = [&](const uint32_t i) {
                if (index[i] != NONE) return index[i];
                const float raise = thick * glm::smoothstep(0.35f, 0.80f, normals[i].y);
                const glm::vec3 p = host.vertices[i].position;

                // the rim lies under the stone
                index[i] = addVertex(p + glm::vec3(0, raise, 0) - normals[i] * 0.01f, glm::normalize(normals[i] + glm::vec3(0, 0.6f, 0)), raise, NO_BOUGH);
                return index[i];
            };
            for (size_t t = 0; t + 2 < host.indices.size() && mb.mesh.triangles() < SNOW_TRIANGLES; t += 3) {
                const uint32_t a = host.indices[t], b = host.indices[t + 1], c = host.indices[t + 2];
                if (std::max({normals[a].y, normals[b].y, normals[c].y}) > 0.45f) mb.triangle(copy(a), copy(b), copy(c));
            }
        }

    private:
        static float lengthOf(const Way &way) {
            float length = 0.0f;
            for (size_t k = 1; k < way.size(); ++k) length += glm::distance(way[k], way[k - 1]);
            return length;
        }

        /** The point of a way after distance m, straight on beyond its ends. */
        static glm::vec3 along(const Way &way, float distance) {
            size_t k = 1;
            while (k + 1 < way.size() && distance > glm::distance(way[k], way[k - 1])) {
                distance -= glm::distance(way[k], way[k - 1]);
                ++k;
            }
            return way[k - 1] + glm::normalize(way[k] - way[k - 1]) * distance;
        }

        /** Each node goes on with its thickest child, the others start new chains; the first node of a chain is its parent. */
        static std::vector<std::vector<int32_t>> chainsOf(const Skeleton &sk) {
            std::vector<std::vector<int32_t>> chains;
            std::vector<int32_t> starts = sk.nodes[0].children;
            for (size_t i = 0; i < starts.size(); ++i) {
                std::vector<int32_t> chain = {sk.nodes[starts[i]].parent, starts[i]};
                while (!sk.nodes[chain.back()].children.empty()) {
                    const std::vector<int32_t> &children = sk.nodes[chain.back()].children;
                    const int32_t next = *std::ranges::max_element(children, {}, [&sk](const int32_t c) { return sk.nodes[c].radius; });
                    std::ranges::copy_if(children, std::back_inserter(starts), [next](const int32_t c) { return c != next; });
                    chain.push_back(next);
                }
                chains.push_back(std::move(chain));
            }
            return chains;
        }

        static glm::vec3 unpackNormal(const uint32_t packed) {
            const glm::vec2 e = glm::vec2(static_cast<int8_t>(packed & 255u), static_cast<int8_t>(packed >> 8 & 255u)) / 127.0f;
            glm::vec3 n = {e, 1.0f - std::abs(e.x) - std::abs(e.y)};
            if (n.z < 0.0f) {
                const glm::vec2 folded = 1.0f - glm::abs(glm::vec2(n.y, n.x));
                n.x = n.x >= 0.0f ? folded.x : -folded.x;
                n.y = e.y >= 0.0f ? folded.y : -folded.y;
            }
            return glm::normalize(n);
        }

        /** The pieces of one straight enough part of a branch. */
        void flush(Way &way, const float radius) {
            if (way.size() >= 2) {
                const float length = lengthOf(way);
                float from = rng.uniform(0.0f, 0.25f);
                while (from < length - 0.12f) {
                    const float to = std::min(from + rng.uniform(0.25f, 0.8f), length);
                    const float half = 0.95f * radius;
                    addLump(way, from, to, half, std::min(1.2f * half + 0.02f, 0.12f), radius > 0.05f ? 5 : 3, 4, NO_BOUGH);
                    from = to + rng.uniform(0.03f, 0.3f);
                }
            }
            way.clear();
        }

        void addSurface(const std::vector<glm::vec3> &positions, const std::vector<float> &thickness, const uint32_t across,
                        const uint32_t stations, const uint32_t bough) {
            std::vector<glm::vec3> normals(positions.size(), glm::vec3(0));
            std::vector<glm::uvec3> faces;
            for (uint32_t k = 0; k + 1 < stations; ++k) {
                for (uint32_t j = 0; j + 1 < across; ++j) {
                    const uint32_t a = k * across + j;
                    faces.emplace_back(a, a + 1, a + across + 1);
                    faces.emplace_back(a, a + across + 1, a + across);
                }
            }
            for (const glm::uvec3 f: faces) {
                glm::vec3 n = glm::cross(positions[f.y] - positions[f.x], positions[f.z] - positions[f.x]);
                if (n.y < 0.0f) n = -n;
                for (const uint32_t i: {f.x, f.y, f.z}) normals[i] += n;
            }
            const auto base = static_cast<uint32_t>(mb.mesh.vertices.size());
            for (size_t i = 0; i < positions.size(); ++i) addVertex(positions[i], glm::normalize(normals[i] + glm::vec3(0, 1e-6f, 0)), thickness[i], bough);
            for (const glm::uvec3 f: faces) mb.triangle(base + f.x, base + f.y, base + f.z);
        }

        uint32_t addVertex(const glm::vec3 p, const glm::vec3 n, const float thickness, const uint32_t bough) {
            const uint32_t i = mb.vertex(p, n, glm::vec3(0), VegetationMaterial::BARK);
            const auto level = static_cast<uint32_t>(std::lround(std::clamp(thickness / SNOW_THICKEST, 0.0f, 1.0f) * 31.0f));
            mb.mesh.vertices[i].packed |= (bough | level << 5) << 16;
            return i;
        }
    };
} // namespace merutilm::biome::mesh
