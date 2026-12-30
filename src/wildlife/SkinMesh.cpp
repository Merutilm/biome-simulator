//
// Created by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "SkinMesh.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <queue>
#include <unordered_map>

namespace merutilm::biome {

    namespace {
        // cells of a block along each axis
        constexpr int32_t BLOCK = 8;

        uint64_t keyOf(const glm::ivec3 &at) {
            const auto part = [](const int32_t v) { return static_cast<uint64_t>(v + (1 << 20)); };
            return part(at.x) << 42 | part(at.y) << 21 | part(at.z);
        }

        /** The sum of the squared distances to planes. */
        struct Quadric {
            // xx xy xz xw yy yz yw zz zw ww
            std::array<double, 10> m = {};

            static Quadric ofPlane(const glm::dvec3 &n, const double w, const double weight) {
                return {{weight * n.x * n.x, weight * n.x * n.y, weight * n.x * n.z, weight * n.x * w, weight * n.y * n.y, weight * n.y * n.z,
                         weight * n.y * w, weight * n.z * n.z, weight * n.z * w, weight * w * w}};
            }

            Quadric &operator+=(const Quadric &other) {
                for (size_t i = 0; i < m.size(); ++i) m[i] += other.m[i];
                return *this;
            }

            [[nodiscard]] double at(const glm::dvec3 &p) const {
                return m[0] * p.x * p.x + m[4] * p.y * p.y + m[7] * p.z * p.z + m[9] +
                       2.0 * (m[1] * p.x * p.y + m[2] * p.x * p.z + m[5] * p.y * p.z + m[3] * p.x + m[6] * p.y + m[8] * p.z);
            }
        };
    } // namespace

    SkinMesh SkinMesh::wrap(const FleshField &field, const float cell) {
        SkinMesh mesh;
        std::unordered_map<uint64_t, uint32_t> pointIn;
        const glm::ivec3 from = glm::ivec3(glm::floor(field.lowest() / cell / static_cast<float>(BLOCK))) - 1;
        const glm::ivec3 to = glm::ivec3(glm::floor(field.highest() / cell / static_cast<float>(BLOCK))) + 1;

        /** An edge of the grid through the skin, from this corner along an axis. */
        struct Crossing {
            glm::ivec3 at;
            int32_t axis;
            bool out;
        };
        std::vector<Crossing> crossings;
        constexpr int32_t SIDE = BLOCK + 1;
        std::array<float, SIDE * SIDE * SIDE> values;
        const auto index = [](const glm::ivec3 &p) { return (p.z * SIDE + p.y) * SIDE + p.x; };
        for (int32_t b = 0; b < (to.x - from.x + 1) * (to.y - from.y + 1) * (to.z - from.z + 1); ++b) {
            const glm::ivec3 size = to - from + 1;
            const glm::ivec3 corner = (from + glm::ivec3(b % size.x, b / size.x % size.y, b / (size.x * size.y))) * BLOCK;
            const float half = 0.5f * static_cast<float>(BLOCK) * cell;
            if (std::abs(field.distance(glm::vec3(corner) * cell + half)) > 1.7321f * half * 1.6f) continue;
            for (int32_t i = 0; i < SIDE * SIDE * SIDE; ++i) {
                values[i] = field.distance(glm::vec3(corner + glm::ivec3(i % SIDE, i / SIDE % SIDE, i / (SIDE * SIDE))) * cell);
            }
            for (int32_t i = 0; i < BLOCK * BLOCK * BLOCK; ++i) {
                const glm::ivec3 at = {i % BLOCK, i / BLOCK % BLOCK, i / (BLOCK * BLOCK)};
                glm::vec3 sum = {};
                int32_t count = 0;

                // the twelve edges of the cell
                for (int32_t axis = 0; axis < 3; ++axis) {
                    for (int32_t k = 0; k < 4; ++k) {
                        glm::ivec3 a = at;
                        a[(axis + 1) % 3] += k & 1;
                        a[(axis + 2) % 3] += k >> 1;
                        glm::ivec3 c = a;
                        ++c[axis];
                        const float u = values[index(a)], v = values[index(c)];
                        if ((u < 0.0f) == (v < 0.0f)) continue;
                        sum += glm::mix(glm::vec3(a), glm::vec3(c), u / (u - v));
                        ++count;
                        if (k == 0) crossings.push_back({corner + a, axis, u < 0.0f});
                    }
                }
                if (count > 0) {
                    pointIn.emplace(keyOf(corner + at), static_cast<uint32_t>(mesh.points.size()));
                    mesh.points.push_back(field.onSkin((glm::vec3(corner) + sum / static_cast<float>(count)) * cell, 1));
                }
            }
        }
        for (const Crossing &crossing: crossings) {
            // the four cells around the edge
            std::array<uint32_t, 4> around = {};
            constexpr std::array<glm::ivec2, 4> TURN = {glm::ivec2(-1, -1), {0, -1}, {0, 0}, {-1, 0}};
            bool whole = true;
            for (size_t k = 0; k < around.size(); ++k) {
                glm::ivec3 at = crossing.at;
                at[(crossing.axis + 1) % 3] += TURN[k].x;
                at[(crossing.axis + 2) % 3] += TURN[k].y;
                const auto found = pointIn.find(keyOf(at));
                whole = whole && found != pointIn.end();
                if (found != pointIn.end()) around[k] = found->second;
            }
            if (!whole) continue;
            if (!crossing.out) std::swap(around[1], around[3]);
            mesh.triangles.emplace_back(around[0], around[1], around[2]);
            mesh.triangles.emplace_back(around[0], around[2], around[3]);
        }
        return mesh;
    }

    SkinMesh SkinMesh::simplified(const size_t most) const {
        SkinMesh out = *this;
        std::vector<glm::uvec3> &faces = out.triangles;
        std::vector<Quadric> quadrics(points.size());
        std::vector<std::vector<uint32_t>> around(points.size());
        const auto areaOf = [&](const glm::uvec3 &f) { return glm::cross(glm::dvec3(out.points[f.y] - out.points[f.x]), glm::dvec3(out.points[f.z] - out.points[f.x])); };
        for (uint32_t i = 0; i < faces.size(); ++i) {
            const glm::dvec3 area = areaOf(faces[i]);
            const double size = glm::length(area);
            for (int32_t k = 0; k < 3; ++k) around[faces[i][k]].push_back(i);
            if (size < 1e-14) continue;
            const glm::dvec3 n = area / size;
            const Quadric plane = Quadric::ofPlane(n, -glm::dot(n, glm::dvec3(out.points[faces[i].x])), size);
            for (int32_t k = 0; k < 3; ++k) quadrics[faces[i][k]] += plane;
        }

        struct Edge {
            double cost;
            uint32_t a, b;
            uint32_t ageA, ageB;
            glm::vec3 to;
            bool operator<(const Edge &other) const { return cost > other.cost; }
        };
        std::vector<uint32_t> ages(points.size(), 0);
        std::vector<bool> dead(faces.size(), false);
        std::priority_queue<Edge> open;
        const auto offer = [&](const uint32_t a, const uint32_t b) {
            Quadric both = quadrics[a];
            both += quadrics[b];
            const glm::vec3 p = out.points[a], q = out.points[b];
            Edge best = {.cost = 1e30, .a = a, .b = b, .ageA = ages[a], .ageB = ages[b], .to = p};
            for (const float u: {0.0f, 0.5f, 1.0f}) {
                const glm::vec3 to = glm::mix(p, q, u);

                // long edges cost a little even on flat skin: no slivers
                const double cost = both.at(to) + 1e-9 * glm::distance(p, q);
                if (cost < best.cost) {
                    best.cost = cost;
                    best.to = to;
                }
            }
            open.push(best);
        };
        for (const glm::uvec3 &f: faces) {
            for (int32_t k = 0; k < 3; ++k) {
                if (f[k] < f[(k + 1) % 3]) offer(f[k], f[(k + 1) % 3]);
            }
        }
        size_t left = faces.size();
        const auto flips = [&](const uint32_t moved, const uint32_t other, const glm::vec3 &to) {
            return std::ranges::any_of(around[moved], [&](const uint32_t i) {
                if (dead[i]) return false;
                const glm::uvec3 f = faces[i];
                if (f.x == other || f.y == other || f.z == other) return false;
                std::array<glm::dvec3, 3> p = {out.points[f.x], out.points[f.y], out.points[f.z]};
                const glm::dvec3 before = glm::cross(p[1] - p[0], p[2] - p[0]);
                for (int32_t k = 0; k < 3; ++k) {
                    if (f[k] == moved) p[k] = to;
                }
                const glm::dvec3 after = glm::cross(p[1] - p[0], p[2] - p[0]);
                return glm::dot(before, after) < 0.25 * glm::length(before) * glm::length(after);
            });
        };
        const auto neighbours = [&](const uint32_t at) {
            std::vector<uint32_t> list;
            for (const uint32_t i: around[at]) {
                if (dead[i]) continue;
                for (int32_t k = 0; k < 3; ++k) {
                    if (faces[i][k] != at) list.push_back(faces[i][k]);
                }
            }
            std::ranges::sort(list);
            list.erase(std::ranges::unique(list).begin(), list.end());
            return list;
        };
        while (left > most && !open.empty()) {
            const Edge edge = open.top();
            open.pop();
            if (ages[edge.a] != edge.ageA || ages[edge.b] != edge.ageB) continue;

            // two points may only meet when they share exactly the two ends of their triangles
            const std::vector<uint32_t> ofA = neighbours(edge.a), ofB = neighbours(edge.b);
            std::vector<uint32_t> shared;
            std::ranges::set_intersection(ofA, ofB, std::back_inserter(shared));
            const bool allowed = shared.size() == 2 && !flips(edge.a, edge.b, edge.to) && !flips(edge.b, edge.a, edge.to);
            if (allowed) {
                out.points[edge.a] = edge.to;
                quadrics[edge.a] += quadrics[edge.b];
                ++ages[edge.a];
                ages[edge.b] = ~0u;
                for (const uint32_t i: around[edge.b]) {
                    if (dead[i]) continue;
                    glm::uvec3 &f = faces[i];
                    if (f.x == edge.a || f.y == edge.a || f.z == edge.a) {
                        dead[i] = true;
                        --left;
                    } else {
                        for (int32_t k = 0; k < 3; ++k) {
                            if (f[k] == edge.b) f[k] = edge.a;
                        }
                        around[edge.a].push_back(i);
                    }
                }
                std::erase_if(around[edge.a], [&](const uint32_t i) { return dead[i]; });
                for (const uint32_t other: neighbours(edge.a)) offer(edge.a, other);
            }
        }

        // only what is still in use
        std::vector<uint32_t> places(out.points.size(), ~0u);
        SkinMesh clean;
        for (size_t i = 0; i < faces.size(); ++i) {
            if (dead[i]) continue;
            glm::uvec3 f = faces[i];
            for (int32_t k = 0; k < 3; ++k) {
                uint32_t &place = places[f[k]];
                if (place == ~0u) {
                    place = static_cast<uint32_t>(clean.points.size());
                    clean.points.push_back(out.points[f[k]]);
                }
                f[k] = place;
            }
            clean.triangles.push_back(f);
        }
        return clean;
    }
} // namespace merutilm::biome
