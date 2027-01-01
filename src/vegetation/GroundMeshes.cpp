//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "GroundMeshes.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include "../terrain/Density.hpp"

namespace merutilm::biome {
    using namespace mesh;

    namespace {
        constexpr glm::vec3 UP = {0, 1, 0};

        glm::vec3 around(const float angle) { return {std::cos(angle), 0, std::sin(angle)}; }

        // ---------------- pieces ----------------

        /** Puts single triangles into the space of one tuft. */
        class PieceBuilder {
            MeshBuilder mb = {};
            Rng &rng;

        public:
            explicit PieceBuilder(Rng &rng) : rng(rng) {}

            [[nodiscard]] uint32_t left() const { return GRASS_TUFT_TRIANGLES - mb.mesh.triangles(); }

            /** The mesh with as many triangles as a tuft has: the rest are points. */
            VegetationMesh finish() {
                if (mb.mesh.vertices.empty()) mb.mesh.vertices.resize(1);
                mb.mesh.indices.resize(3 * GRASS_TUFT_TRIANGLES);
                return std::move(mb.mesh);
            }

            /**
             * A fallen leaf of four triangles: base, sides, tip and the middle, which lies deepest. grass.vert gives the
             * corners their uv, grass_depth.frag cuts the outline. half: length and width (m), broad: where along it is widest
             */
            void leaf(const glm::vec3 centre, const glm::vec2 half, const float broad, const float curl, const glm::vec3 color) {
                if (left() < 4) return;
                const float yaw = rng.uniform(0, 2 * PI);
                const glm::vec3 along = glm::normalize(around(yaw) + UP * rng.uniform(-0.12f, 0.12f)), across = glm::cross(along, UP);
                const auto raised = [&] { return UP * (half.x * curl * rng.uniform(0.1f, 1.0f)); };
                const std::array<glm::vec3, 5> points = {centre - along * half.x + raised(),
                                                         centre + along * (half.x * broad) + across * half.y + raised(),
                                                         centre + along * half.x + raised(),
                                                         centre + along * (half.x * broad) - across * half.y + raised(),
                                                         centre + along * (half.x * 0.5f * broad)};
                std::array<uint32_t, 5> v = {};
                for (uint32_t k = 0; k < 5; ++k) {
                    // the sides turn toward the middle
                    const glm::vec3 inward = k == 4 ? glm::vec3(0) : points[4] - points[k];
                    const glm::vec3 n = glm::normalize(UP + inward * (0.5f * curl / half.x));
                    v[k] = mb.vertex(points[k], n, color * (k == 4 ? 0.85f : 1.0f), VegetationMaterial::LEAF);
                    mb.mesh.vertices[v[k]].packed = (mb.mesh.vertices[v[k]].packed & ~(15u << 26)) | k << 26;
                }
                for (uint32_t k = 0; k < 4; ++k) mb.triangle(v[k], v[(k + 1) % 4], v[4]);
            }

            /** Two triangles with the corners of a leaf: a petal. */
            void petal(const glm::vec3 centre, const float size, const glm::vec3 color) {
                if (left() < 2) return;
                const glm::vec3 along = around(rng.uniform(0, 2 * PI)) + UP * rng.uniform(-0.3f, 0.3f), across = glm::normalize(glm::cross(along, UP));
                const glm::vec3 n = glm::normalize(UP - along * rng.uniform(-0.3f, 0.3f));
                const std::array<glm::vec3, 4> points = {-along, across * 0.8f, along, -across * 0.8f};
                std::array<uint32_t, 4> v = {};
                for (uint32_t k = 0; k < 4; ++k) {
                    v[k] = mb.vertex(centre + points[k] * size + UP * (0.3f * size), n, color, VegetationMaterial::LEAF);
                    mb.mesh.vertices[v[k]].packed = (mb.mesh.vertices[v[k]].packed & ~(15u << 26)) | k << 26;
                }
                mb.triangle(v[0], v[1], v[2]);
                mb.triangle(v[0], v[2], v[3]);
            }

            /** Three sides that run out into a point. */
            void spike(const glm::vec3 from, const glm::vec3 to, const float radius, const glm::vec3 color) {
                if (left() < 3) return;
                const glm::vec3 axis = glm::normalize(to - from), side = anyPerpendicular(axis), up = glm::cross(axis, side);
                std::array<uint32_t, 3> ring = {};
                for (uint32_t k = 0; k < 3; ++k) {
                    const float a = 2 * PI * static_cast<float>(k) / 3.0f;
                    const glm::vec3 n = side * std::cos(a) + up * std::sin(a);
                    ring[k] = mb.vertex(from + n * radius, glm::normalize(n + UP * 0.3f), color, VegetationMaterial::FLESH);
                }
                const uint32_t tip = mb.vertex(to, UP, color * 1.1f, VegetationMaterial::FLESH);
                for (uint32_t k = 0; k < 3; ++k) mb.triangle(ring[k], ring[(k + 1) % 3], tip);
            }

            /** A stick with one bend: three sides, two lengths. */
            void stick(const glm::vec3 from, const glm::vec3 bend, const glm::vec3 to, const float radius, const glm::vec3 color) {
                if (left() < 12) return;
                const std::array<glm::vec3, 3> line = {from, bend, to};
                const glm::vec3 axis = glm::normalize(to - from), side = anyPerpendicular(axis), up = glm::cross(axis, side);
                std::array<std::array<uint32_t, 3>, 3> rings = {};
                for (uint32_t i = 0; i < 3; ++i) {
                    const float r = radius * (1.0f - 0.25f * static_cast<float>(i));
                    const glm::vec3 tone = color * rng.uniform(0.85f, 1.15f);
                    for (uint32_t k = 0; k < 3; ++k) {
                        const float a = 2 * PI * static_cast<float>(k) / 3.0f;
                        const glm::vec3 n = side * std::cos(a) + up * std::sin(a);
                        rings[i][k] = mb.vertex(line[i] + n * r, glm::normalize(n + UP * 0.2f), tone, VegetationMaterial::FLESH);
                    }
                }
                for (uint32_t i = 0; i < 2; ++i) {
                    for (uint32_t k = 0; k < 3; ++k) {
                        mb.triangle(rings[i][k], rings[i + 1][k], rings[i + 1][(k + 1) % 3]);
                        mb.triangle(rings[i][k], rings[i + 1][(k + 1) % 3], rings[i][(k + 1) % 3]);
                    }
                }
            }

            /**
             * Stone that sticks out of the ground: corners on the ground, half way up (band) and a top. sharp: broken faces.
             * half: extent along x, y, z (m)
             */
            void stone(const glm::vec3 centre, const glm::vec3 half, const uint32_t corners, const bool band, const bool sharp, const glm::vec3 color) {
                if (left() < corners * (band ? 3 : 1)) return;
                const float yaw = rng.uniform(0, 2 * PI);
                const glm::vec3 x = around(yaw) * half.x, z = around(yaw + 0.5f * PI) * half.z;
                std::vector<glm::vec3> low, middle;
                for (uint32_t k = 0; k < corners; ++k) {
                    const float a = 2 * PI * (static_cast<float>(k) + rng.uniform(-0.22f, 0.22f)) / static_cast<float>(corners);
                    const float r = rng.uniform(sharp ? 0.7f : 0.88f, 1.12f);
                    const glm::vec3 out = x * (std::cos(a) * r) + z * (std::sin(a) * r);
                    low.push_back(centre + out - UP * 0.006f);
                    middle.push_back(centre + out * rng.uniform(sharp ? 0.55f : 0.70f, 0.85f) + UP * (half.y * rng.uniform(0.62f, 0.80f)));
                }
                const glm::vec3 top = centre + UP * half.y + (x + z) * rng.uniform(-0.2f, 0.2f);
                const auto face = [&](const glm::vec3 a, const glm::vec3 b, const glm::vec3 c) {
                    const glm::vec3 flat = glm::normalize(glm::cross(b - a, c - a)) * (glm::cross(b - a, c - a).y < 0 ? -1.0f : 1.0f);
                    const auto normal = [&](const glm::vec3 p) { return sharp ? flat : glm::normalize((p - centre) / (half * half) + UP * 1e-3f); };
                    const glm::vec3 tone = sharp ? color * rng.uniform(0.85f, 1.12f) : color;
                    std::array<uint32_t, 3> v = {};
                    for (uint32_t k = 0; k < 3; ++k) {
                        const glm::vec3 p = std::array{a, b, c}[k];
                        v[k] = mb.vertex(p, normal(p), tone, VegetationMaterial::FLESH);
                    }
                    mb.triangle(v[0], v[1], v[2]);
                };
                for (uint32_t k = 0; k < corners; ++k) {
                    const uint32_t next = (k + 1) % corners;
                    if (band) {
                        face(low[k], middle[k], middle[next]);
                        face(low[k], middle[next], low[next]);
                    }
                    face(band ? middle[k] : low[k], top, band ? middle[next] : low[next]);
                }
            }

            /** The upper half of a body that lies along an axis: a cone, a nut, a snail. radii: at a third and at two thirds of the length. */
            void body(const glm::vec3 centre, const float yaw, const float length, const glm::vec2 radii, const glm::vec3 color, const glm::vec3 endColor) {
                if (left() < 12) return;
                const glm::vec3 along = around(yaw), across = around(yaw + 0.5f * PI);
                const auto point = [&](const float u, const float r, const float a) {
                    return centre + along * ((u - 0.5f) * length) + (across * std::cos(a) + UP * std::sin(a)) * r + UP * (0.35f * std::max(radii.x, radii.y));
                };
                const auto add = [&](const float u, const float r, const float a, const float lean, const glm::vec3 c) {
                    return mb.vertex(point(u, r, a), across * std::cos(a) + UP * std::sin(a) + along * lean, c, VegetationMaterial::FLESH);
                };
                const uint32_t first = add(0, 0, 0.5f * PI, -1.2f, color), last = add(1, 0, 0.5f * PI, 1.2f, endColor);
                std::array<std::array<uint32_t, 4>, 2> rings = {};
                for (uint32_t k = 0; k < 4; ++k) {
                    const float a = glm::mix(-0.12f, 1.12f, static_cast<float>(k) / 3.0f) * PI;
                    rings[0][k] = add(0.3f, radii.x, a, -0.35f, color);
                    rings[1][k] = add(0.7f, radii.y, a, 0.35f, glm::mix(color, endColor, 0.4f));
                }
                for (uint32_t k = 0; k < 3; ++k) {
                    mb.triangle(first, rings[0][k], rings[0][k + 1]);
                    mb.triangle(rings[0][k], rings[1][k], rings[1][k + 1]);
                    mb.triangle(rings[0][k], rings[1][k + 1], rings[0][k + 1]);
                    mb.triangle(rings[1][k], last, rings[1][k + 1]);
                }
            }

            /** One half of a mussel, its hollow side down: a fan from the hinge, higher in the middle. */
            void shell(const glm::vec3 centre, const float yaw, const float size, const glm::vec3 color) {
                if (left() < 12) return;
                const glm::vec3 along = around(yaw), across = around(yaw + 0.5f * PI);
                const uint32_t hinge = mb.vertex(centre - along * size, UP - along, color * 0.8f, VegetationMaterial::FLESH);
                std::array<std::array<uint32_t, 5>, 2> rings = {};
                for (uint32_t k = 0; k < 5; ++k) {
                    const float a = glm::mix(-1.0f, 1.0f, static_cast<float>(k) / 4.0f), wide = 1.05f * a;
                    const glm::vec3 way = along * std::cos(wide) + across * std::sin(wide);
                    rings[0][k] = mb.vertex(centre - along * size + way * size + UP * (size * 0.52f * (1.0f - 0.75f * a * a)), UP * 1.2f + across * a, color, VegetationMaterial::FLESH);
                    rings[1][k] = mb.vertex(centre - along * size + way * (size * (1.95f - 0.35f * a * a)) - UP * 0.004f, UP * 0.5f + way, color * 1.08f, VegetationMaterial::FLESH);
                }
                for (uint32_t k = 0; k < 4; ++k) {
                    mb.triangle(hinge, rings[0][k], rings[0][k + 1]);
                    mb.triangle(rings[0][k], rings[1][k], rings[1][k + 1]);
                    mb.triangle(rings[0][k], rings[1][k + 1], rings[0][k + 1]);
                }
            }

            /** A flake that arches over the ground. */
            void flake(const glm::vec3 centre, const glm::vec2 half, const glm::vec3 color) {
                if (left() < 4) return;
                const float yaw = rng.uniform(0, 2 * PI);
                const glm::vec3 along = around(yaw) * half.x, across = around(yaw + 0.5f * PI) * half.y;
                const float high = half.y * rng.uniform(0.25f, 0.6f);
                std::array<uint32_t, 6> v = {};
                for (uint32_t k = 0; k < 6; ++k) {
                    const float u = k < 3 ? -1.0f : 1.0f, w = static_cast<float>(k % 3) - 1.0f;
                    const glm::vec3 p = centre + along * (u * rng.uniform(0.45f, 1.25f)) + across * (w * rng.uniform(0.5f, 1.2f)) + UP * (w == 0.0f ? high : rng.uniform(-0.004f, 0.004f));
                    v[k] = mb.vertex(p, UP + across / half.y * (0.7f * w), color * rng.uniform(0.65f, 1.25f), VegetationMaterial::FLESH);
                }
                for (const uint32_t k: {0u, 1u}) {
                    mb.triangle(v[k], v[k + 3], v[k + 4]);
                    mb.triangle(v[k], v[k + 4], v[k + 1]);
                }
            }
        };

        // ---------------- mounds ----------------

        /** Noise that closes around a circle, -0.5 .. 0.5. */
        float ringNoise(const float angle, const float waves, const float level, const uint32_t seed) {
            const float r = waves / (2 * PI);
            return calc::gradient_noise({r * std::cos(angle) + 7.3f, level, r * std::sin(angle) + 3.1f}, seed);
        }

        /** The shape of one mound: its surface at a place, 1 = as high as the instance says, at the radius of the thing 1. */
        struct Heap {
            MoundKind kind;
            float width;
            uint32_t seed;

            [[nodiscard]] float rim(const float angle) const {
                const float torn = 0.55f + 1.2f * ringNoise(angle, 7.0f, 0.5f, seed) + 0.5f * ringNoise(angle, 19.0f, 1.5f, seed);
                return 1.0f + width * std::max(0.55f + torn, 0.25f);
            }

            [[nodiscard]] float height(const float radius, const float angle) const {
                const float crest = std::clamp(0.68f + 0.9f * ringNoise(angle, 4.0f, 2.5f, seed), 0.15f, 1.0f);
                const float t = std::clamp((radius - 0.9f) / (rim(angle) - 0.9f), 0.0f, 1.0f);

                // it runs out flat
                const float fall = std::pow(1.0f - t, 2.2f);
                const glm::vec3 p = {radius * std::cos(angle), 0.0f, radius * std::sin(angle)};
                float lumps = 0.16f * calc::gradient_noise(p * (5.0f / width), seed + 1);

                // cushions with creases between them
                if (kind == MoundKind::MOSS) lumps = 0.55f * std::sqrt(std::abs(calc::gradient_noise(p * (4.0f / width), seed + 1))) - 0.15f;
                if (kind == MoundKind::DRIFT) lumps = 0.0f;
                return crest * fall + lumps * glm::smoothstep(0.0f, 0.3f, fall) - (kind == MoundKind::DRIFT ? 0.35f : 0.6f) * t * t * t * t * t;
            }
        };

        /** Solid leaf or blade without a card: its light comes through. */
        uint32_t leafPoint(MeshBuilder &mb, const glm::vec3 p, const glm::vec3 n, const float tone) {
            return mb.vertex(p, n, glm::vec3(tone), VegetationMaterial::LEAF);
        }

        /** vegetation.vert tells the grass from the leaves by its corner. */
        uint32_t bladePoint(MeshBuilder &mb, const glm::vec3 p, const glm::vec3 n, const float tone) { return mb.leafVertex(p, n, glm::vec3(tone), 1, 3); }
    } // namespace

    VegetationMesh generateGroundPiece(const uint32_t worldSeed, const GroundPiece kind, const uint32_t variant) {
        Rng rng(seedOf(worldSeed, 0xFFF0u + static_cast<uint32_t>(kind), variant));
        PieceBuilder pieces(rng);
        const auto spot = [&rng](const float reach) { return around(rng.uniform(0, 2 * PI)) * (reach * std::sqrt(rng.uniform(0.02f, 1.0f))); };
        const auto twig = [&](const glm::vec3 color) {
            const glm::vec3 at = spot(0.12f), way = around(rng.uniform(0, 2 * PI)) * rng.uniform(0.04f, 0.09f);
            pieces.spike(at - way + UP * 0.004f, at + way + UP * rng.uniform(0.002f, 0.012f), rng.uniform(0.0018f, 0.0030f), color);
        };
        constexpr glm::vec3 WOOD = {0.098f, 0.086f, 0.066f};
        switch (kind) {
            case GroundPiece::BROWN_LEAVES:
            case GroundPiece::AUTUMN_LEAVES:
            case GroundPiece::GINKGO_LEAVES:
            case GroundPiece::BAMBOO_LEAVES: {
                const bool fan = kind == GroundPiece::GINKGO_LEAVES, narrow = kind == GroundPiece::BAMBOO_LEAVES;
                const glm::vec2 length = narrow ? glm::vec2(0.055f, 0.085f) : fan ? glm::vec2(0.026f, 0.038f) : glm::vec2(0.036f, 0.062f);
                for (uint32_t i = 0; i < 3; ++i) {
                    const float half = rng.uniform(length.x, length.y);
                    const float wide = narrow ? rng.uniform(0.15f, 0.21f) : fan ? rng.uniform(1.0f, 1.2f) : rng.uniform(0.80f, 1.05f);

                    // the colour comes from the biome (pieceColor in ground_pieces.glsl)
                    pieces.leaf(spot(0.17f) + UP * rng.uniform(0.001f, 0.008f), {half, half * wide}, fan ? 0.45f : 0.0f,
                                rng.uniform(0.12f, narrow ? 0.25f : 0.50f), glm::vec3(rng.uniform(0.34f, 0.60f)));
                }
                twig(WOOD);
                break;
            }
            case GroundPiece::NEEDLES:
                for (uint32_t i = 0; i < 2; ++i) {
                    const float half = rng.uniform(0.05f, 0.08f);
                    pieces.leaf(spot(0.13f) + UP * 0.004f, {half, half * 0.62f}, 0.0f, 0.12f, glm::vec3(rng.uniform(0.34f, 0.60f)));
                }
                for (uint32_t i = 0; i < 2; ++i) twig(WOOD * rng.uniform(0.8f, 1.5f));
                break;
            case GroundPiece::TWIGS: {
                const glm::vec3 way = around(rng.uniform(0, 2 * PI)), side = glm::cross(way, UP);
                const float half = rng.uniform(0.09f, 0.20f), thick = rng.uniform(0.0035f, 0.0075f);
                const glm::vec3 color = WOOD * rng.uniform(0.8f, 1.6f);
                const glm::vec3 bend = side * (half * rng.uniform(-0.25f, 0.25f)) + UP * rng.uniform(0.006f, 0.018f);
                pieces.stick(-way * half + UP * thick, bend, way * half + UP * rng.uniform(0.0f, 0.015f), thick, color);
                pieces.spike(bend, bend + (way * rng.uniform(0.4f, 0.8f) + side * rng.uniform(-0.7f, 0.7f)) * half + UP * 0.012f, 0.6f * thick, color);
                break;
            }
            case GroundPiece::CONES: {
                const float length = rng.uniform(0.05f, 0.095f), thick = length * rng.uniform(0.22f, 0.32f);
                pieces.body(spot(0.05f), rng.uniform(0, 2 * PI), length, {thick, thick * 0.78f}, glm::vec3(0.105f, 0.080f, 0.052f) * rng.uniform(0.8f, 1.3f), {0.070f, 0.055f, 0.038f});
                twig(WOOD);
                break;
            }
            case GroundPiece::NUTS: {
                const float length = rng.uniform(0.020f, 0.028f);
                pieces.body(spot(0.09f), rng.uniform(0, 2 * PI), length, {length * 0.36f, length * 0.34f}, {0.13f, 0.09f, 0.05f}, {0.36f, 0.21f, 0.09f});
                twig(WOOD);
                break;
            }
            case GroundPiece::PEBBLES:
            case GroundPiece::CHIPS: {
                const bool sharp = kind == GroundPiece::CHIPS;
                const auto grey = [&rng] { return glm::vec3(rng.uniform(0.38f, 0.62f)); };
                const auto shape = [&](const float size) {
                    return glm::vec3(size, size * (sharp ? rng.uniform(0.45f, 0.85f) : rng.uniform(0.40f, 0.65f)), size * rng.uniform(0.6f, 0.95f));
                };
                if (variant == 0) {
                    pieces.stone(spot(0.08f), shape(rng.uniform(0.030f, 0.046f)), 5, true, sharp, grey());
                } else if (variant == 1) {
                    pieces.stone(spot(0.10f), shape(rng.uniform(0.022f, 0.032f)), 4, true, sharp, grey());
                    pieces.stone(spot(0.16f), shape(0.013f), 3, false, sharp, grey());
                } else {
                    // gravel
                    const uint32_t corners = variant == 2 ? 5 : 3;
                    while (pieces.left() >= corners) pieces.stone(spot(0.19f), shape(rng.uniform(0.007f, variant == 2 ? 0.019f : 0.013f)), corners, false, sharp, grey());
                }
                break;
            }
            case GroundPiece::SHELLS: {
                constexpr std::array<glm::vec3, 4> COLORS = {{{0.66f, 0.60f, 0.50f}, {0.60f, 0.47f, 0.40f}, {0.40f, 0.36f, 0.36f}, {0.74f, 0.70f, 0.62f}}};
                pieces.shell(spot(0.07f), rng.uniform(0, 2 * PI), rng.uniform(0.018f, 0.032f), COLORS[variant]);

                // a splinter of another one
                pieces.stone(spot(0.16f), {0.011f, 0.003f, 0.007f}, 3, false, true, COLORS[(variant + 1) % 4]);
                break;
            }
            case GroundPiece::SNAILS: {
                const float length = rng.uniform(0.022f, 0.045f);
                pieces.body(spot(0.08f), rng.uniform(0, 2 * PI), length, {length * 0.30f, length * 0.17f}, variant < 2 ? glm::vec3(0.56f, 0.46f, 0.34f) : glm::vec3(0.72f, 0.68f, 0.60f),
                            {0.36f, 0.27f, 0.21f});
                pieces.stone(spot(0.15f), {0.013f, 0.007f, 0.009f}, 3, false, true, {0.70f, 0.66f, 0.58f});
                break;
            }
            case GroundPiece::DRIFT: {
                const glm::vec3 way = around(rng.uniform(0, 2 * PI)), side = glm::cross(way, UP);
                const float half = rng.uniform(0.07f, 0.17f), thick = rng.uniform(0.005f, 0.011f);

                // sticks that the sea has bleached, and dark weed
                const glm::vec3 color = variant < 3 ? glm::vec3(0.46f, 0.42f, 0.36f) * rng.uniform(0.8f, 1.15f) : glm::vec3(0.075f, 0.055f, 0.030f);
                pieces.stick(-way * half + UP * (0.6f * thick), side * (half * rng.uniform(-0.35f, 0.35f)) + UP * thick, way * half + UP * (0.4f * thick), thick, color);
                pieces.spike(spot(0.05f), spot(0.16f) + UP * 0.004f, 0.4f * thick, color * 0.8f);
                break;
            }
            case GroundPiece::PETALS:
                for (uint32_t i = 0; i < 7; ++i) pieces.petal(spot(0.21f) + UP * 0.002f, rng.uniform(0.008f, 0.012f), glm::vec3(rng.uniform(0.70f, 0.95f)));
                break;
            case GroundPiece::BARK:
                for (uint32_t i = 0; i < 3; ++i) {
                    pieces.flake(spot(0.15f), {rng.uniform(0.018f, 0.050f), rng.uniform(0.010f, 0.020f)}, glm::vec3(0.088f, 0.078f, 0.060f) * rng.uniform(0.7f, 1.4f));
                }
                twig(WOOD);
                break;
            default: break;
        }
        return pieces.finish();
    }

    namespace mesh {
        void buildMound(MeshBuilder &mb, const TreeSpecies &species, Rng &rng, const uint32_t lod) {
            // half the width of the ring and the radius (m) of a usual thing of each size
            static constexpr std::array<float, 3> WIDTHS = {1.90f, 1.25f, 0.75f}, USUAL = {0.18f, 0.40f, 0.95f};

            // where the rings lie: up to 1 in the shares of the foot, then from there to the rim
            static constexpr std::array FINE = {0.70f, 0.95f, 1.16f, 1.38f, 1.64f, 2.0f};
            static constexpr std::array DRIFT = {0.80f, 1.12f, 1.35f, 1.57f, 1.78f, 2.0f};
            static constexpr std::array COARSE = {0.80f, 1.12f, 1.50f, 2.0f};
            const auto kind = static_cast<MoundKind>(species.moundKind);
            const Heap heap = {kind, WIDTHS[species.moundSize] * (kind == MoundKind::DRIFT ? 1.5f : 1.0f), static_cast<uint32_t>(rng.uniform(0, 1e6f))};
            const bool drift = kind == MoundKind::DRIFT;
            const std::span<const float> rings = lod > 0 ? std::span<const float>(COARSE) : drift ? std::span<const float>(DRIFT) : std::span<const float>(FINE);
            const uint32_t sides = lod > 0 ? 13 : drift ? 30 : 20;
            const auto point = [&heap](const float ring, const float angle) {
                const float radius = ring <= 1.0f ? ring : glm::mix(1.0f, heap.rim(angle), ring - 1.0f);
                return glm::vec3(radius * std::cos(angle), heap.height(radius, angle), radius * std::sin(angle));
            };

            // the middle is as high as what is around it: beside a stone that does not fill it a pit or a peak would be seen
            float level = 0.0f;
            for (uint32_t k = 0; k < sides; ++k) level += heap.height(rings[0], 2 * PI * static_cast<float>(k) / static_cast<float>(sides)) / static_cast<float>(sides);
            const uint32_t middle = mb.vertex({0, level, 0}, UP, glm::vec3(0.45f), VegetationMaterial::BARK);
            const auto base = static_cast<uint32_t>(mb.mesh.vertices.size());
            for (const float ring: rings) {
                for (uint32_t k = 0; k < sides; ++k) {
                    constexpr float E = 0.04f;

                    // uneven steps: no spokes
                    const float a = 2 * PI * (static_cast<float>(k) + rng.uniform(-0.25f, 0.25f)) / static_cast<float>(sides);
                    const glm::vec3 p = point(ring, a), further = point(std::min(ring + E, 2.0f), a) - point(ring - E, a);
                    const glm::vec3 beside = point(ring, a + E) - point(ring, a - E);
                    const float shade = 1.0f + 0.3f * calc::gradient_noise(p * (3.0f / heap.width), heap.seed + 3) + (ring < 1.2f ? -0.06f : 0.0f);

                    // toward the rim it is lit like the ground, so that no edge is seen where it goes into that: some centimetres
                    // higher than its own rim where the ground is uneven
                    const float own = glm::smoothstep(0.0f, 0.4f, p.y);
                    const float risen = glm::smoothstep(0.25f, 0.95f, p.y);
                    const glm::vec3 n = glm::normalize(glm::mix(UP, glm::normalize(glm::cross(beside, further)), risen));
                    mb.vertex(p, n, glm::vec3(drift ? 0.5f : 0.5f * glm::mix(1.0f, shade, own)), VegetationMaterial::BARK);
                }
            }
            for (uint32_t k = 0; k < sides; ++k) mb.triangle(middle, base + (k + 1) % sides, base + k);
            for (uint32_t i = 0; i + 1 < rings.size(); ++i) {
                for (uint32_t k = 0; k < sides; ++k) {
                    const uint32_t a = base + i * sides + k, b = base + i * sides + (k + 1) % sides;
                    mb.triangle(a, b, b + sides);
                    mb.triangle(a, b + sides, a + sides);
                }
            }

            // what lies and grows on it keeps its size in m: usual things are divided by the radius of the foot, heights by that of the heap
            constexpr float HEIGHT = 0.11f;
            const float metre = 1.0f / USUAL[species.moundSize], up = 1.0f / HEIGHT;
            const auto place = [&](const float from, const float to) {
                const float a = rng.uniform(0, 2 * PI);
                return point(rng.uniform(from, to), a);
            };
            if (kind == MoundKind::LITTER) {
                for (uint32_t i = 0; i < (lod == 0 ? 24u : 8u); ++i) {
                    const glm::vec3 at = place(1.0f, 1.62f);
                    const float a = rng.uniform(0, 2 * PI), half = metre * rng.uniform(0.026f, 0.050f) * (lod == 0 ? 1.0f : 1.4f);
                    const glm::vec3 along = around(a) * half, across = around(a + 0.5f * PI) * (half * rng.uniform(0.30f, 0.46f));
                    const float tone = rng.uniform(0.30f, 0.62f);
                    const auto lifted = [&] { return UP * (up * rng.uniform(0.004f, 0.020f)); };
                    const std::array<uint32_t, 6> v = {leafPoint(mb, at - along + lifted(), UP, tone), leafPoint(mb, at - along * 0.3f + across + lifted(), UP + across / half * 0.4f, tone),
                                                       leafPoint(mb, at + along * 0.45f + across * 0.75f + lifted(), UP + across / half * 0.4f, tone), leafPoint(mb, at + along + lifted(), UP, tone),
                                                       leafPoint(mb, at + along * 0.45f - across * 0.75f + lifted(), UP - across / half * 0.4f, tone), leafPoint(mb, at - along * 0.3f - across + lifted(), UP - across / half * 0.4f, tone)};
                    for (uint32_t k = 1; k + 1 < 6; ++k) mb.triangle(v[0], v[k], v[k + 1]);
                }
            } else if (kind == MoundKind::GRASS) {
                for (uint32_t i = 0; i < (lod == 0 ? 44u : 14u); ++i) {
                    const glm::vec3 at = place(1.02f, 1.55f) - UP * 0.1f;
                    const float high = rng.uniform(0.07f, 0.24f), wide = metre * rng.uniform(0.0035f, 0.0060f) * (lod == 0 ? 1.0f : 1.8f);
                    const glm::vec3 out = glm::normalize(glm::vec3(at.x, 0, at.z) + around(rng.uniform(0, 2 * PI)) * 0.9f), side = around(rng.uniform(0, 2 * PI)) * wide;
                    const glm::vec3 bend = at + UP * (0.62f * high * up) + out * (metre * high * 0.18f), tip = at + UP * (high * up) + out * (metre * high * rng.uniform(0.35f, 0.8f));
                    const glm::vec3 n = glm::normalize(UP + out * 0.4f);
                    const uint32_t a = bladePoint(mb, at - side, n, 0.18f), b = bladePoint(mb, at + side, n, 0.18f);
                    const uint32_t c = bladePoint(mb, bend + side * 0.8f, n, 0.42f), d = bladePoint(mb, bend - side * 0.8f, n, 0.42f), e = bladePoint(mb, tip, n, 0.60f);
                    mb.triangle(a, b, c);
                    mb.triangle(a, c, d);
                    mb.triangle(d, c, e);
                }
            } else if (kind == MoundKind::SCREE) {
                for (uint32_t i = 0; i < (lod == 0 ? 14u : 4u); ++i) {
                    const glm::vec3 at = place(1.0f, 1.75f);
                    const float size = rng.uniform(0.012f, 0.045f) * rng.uniform(0.6f, 1.0f), turn = rng.uniform(0, 2 * PI);
                    const float tone = rng.uniform(0.40f, 0.72f);

                    // a broken block: five sides and a slanted top
                    const float flat = rng.uniform(0.35f, 0.70f);
                    const glm::vec2 slant = {rng.uniform(-0.35f, 0.35f), rng.uniform(-0.35f, 0.35f)};
                    std::array<glm::vec3, 5> low = {}, high = {};
                    for (uint32_t k = 0; k < 5; ++k) {
                        const glm::vec3 out = around(turn + 2 * PI * (static_cast<float>(k) + rng.uniform(-0.25f, 0.25f)) / 5.0f) * rng.uniform(0.75f, 1.2f);
                        low[k] = at + out * (size * metre) - UP * (0.35f * size * up);
                        high[k] = at + out * (size * metre * rng.uniform(0.6f, 0.9f)) + UP * (size * up * (flat + slant.x * out.x + slant.y * out.z));
                    }
                    const auto face = [&](const glm::vec3 a, const glm::vec3 b, const glm::vec3 c, const float light) {
                        // in the units of the mesh: vegetation.vert stretches the normals back
                        const glm::vec3 n = glm::cross(b - a, c - a);
                        const uint32_t first = mb.vertex(a, n, glm::vec3(light), VegetationMaterial::BARK);
                        mb.vertex(b, n, glm::vec3(light), VegetationMaterial::BARK);
                        mb.triangle(first, first + 1, mb.vertex(c, n, glm::vec3(light), VegetationMaterial::BARK));
                    };
                    for (uint32_t k = 0; k < 5; ++k) {
                        const uint32_t next = (k + 1) % 5;
                        const float light = tone * rng.uniform(0.80f, 1.05f);
                        face(low[k], high[k], high[next], light);
                        face(low[k], high[next], low[next], light);
                        if (k > 0 && k < 4) face(high[0], high[next], high[k], 1.08f * tone);
                    }
                }
            }
        }

        void buildMudPlates(MeshBuilder &mb, const TreeSpecies &species, Rng &rng, const uint32_t lod) {
            const auto noise = static_cast<uint32_t>(rng.uniform(0, 1e6f));
            const float RADIUS = species.footprint.x, PITCH = species.footprint.y;
            const auto rim = [&](const float angle) { return RADIUS * (0.80f + 0.55f * ringNoise(angle, 5.0f, 0.5f, noise) + 0.25f * ringNoise(angle, 13.0f, 1.5f, noise)); };

            // the ground between the plates, darker than they are; plain again where they end, then below the ground
            const uint32_t middle = mb.vertex({0, 0.016f, 0}, UP, glm::vec3(0.27f), VegetationMaterial::BARK);
            constexpr uint32_t SIDES = 28, RINGS = 3;
            constexpr std::array<glm::vec3, RINGS> SHEET = {{{0.70f, 0.015f, 0.29f}, {0.99f, 0.009f, 0.48f}, {1.28f, -0.05f, 0.50f}}};
            for (uint32_t k = 0; k < SIDES; ++k) {
                const float a = 2 * PI * static_cast<float>(k) / SIDES;
                for (const glm::vec3 &ring: SHEET) mb.vertex(around(a) * (ring.x * rim(a)) + UP * ring.y, UP, glm::vec3(ring.z), VegetationMaterial::BARK);
            }
            for (uint32_t k = 0; k < SIDES; ++k) {
                const uint32_t a = middle + 1 + RINGS * k, b = middle + 1 + RINGS * ((k + 1) % SIDES);
                mb.triangle(middle, b, a);
                for (uint32_t r = 0; r + 1 < RINGS; ++r) {
                    mb.triangle(a + r, b + r, b + r + 1);
                    mb.triangle(a + r, b + r + 1, a + r + 1);
                }
            }

            // one point in every cell of a grid; a plate is what lies nearest to its point
            const auto cells = static_cast<int32_t>(std::ceil(1.3f * RADIUS / PITCH)) + 1;
            const auto site = [&](const glm::ivec2 cell) {
                const uint32_t h = calc::hash_lattice({cell.x, cell.y, 5}, noise);
                return (glm::vec2(cell) + 0.12f + 0.76f * glm::vec2(h & 1023u, h >> 10 & 1023u) / 1023.0f) * PITCH;
            };
            for (int32_t j = -cells; j <= cells; ++j) {
                for (int32_t i = -cells; i <= cells; ++i) {
                    const glm::vec2 centre = site({i, j});
                    const float reach = glm::length(centre) / rim(std::atan2(centre.y, centre.x));

                    // toward the rim more and more of them are missing
                    const bool missing = reach > 0.98f || rng.uniform() < 0.02f + 0.45f * glm::smoothstep(0.78f, 1.0f, reach);
                    std::vector<glm::vec2> corners = {{-PITCH, -PITCH}, {PITCH, -PITCH}, {PITCH, PITCH}, {-PITCH, PITCH}};
                    for (int32_t k = 0; k < 25 && !missing; ++k) {
                        const glm::ivec2 other = {k % 5 - 2, k / 5 - 2};
                        const glm::vec2 way = site(glm::ivec2(i, j) + other) - centre;
                        const float half = 0.5f * glm::dot(way, way);
                        std::vector<glm::vec2> kept;
                        for (size_t c = 0; other != glm::ivec2(0) && c < corners.size(); ++c) {
                            const glm::vec2 a = corners[c], b = corners[(c + 1) % corners.size()];
                            const float da = half - glm::dot(a, way), db = half - glm::dot(b, way);
                            if (da >= 0) kept.push_back(a);
                            if ((da >= 0) != (db >= 0)) kept.push_back(glm::mix(a, b, da / (da - db)));
                        }
                        if (other != glm::ivec2(0)) corners = std::move(kept);
                    }
                    if (!missing && corners.size() > 2) {
                        const float shrunk = rng.uniform(0.92f, 0.98f), curl = rng.uniform(0.006f, 0.026f) * (1.0f - 0.4f * reach), base = rng.uniform(0.020f, 0.028f);
                        const float tone = 0.5f * rng.uniform(0.92f, 1.16f);
                        const glm::vec2 tilt = {rng.uniform(-0.05f, 0.05f), rng.uniform(-0.05f, 0.05f)};
                        const auto lifted = [&](const glm::vec2 p) {
                            const float r = glm::length(p) / (0.6f * PITCH);
                            return centre + p * shrunk * (1.0f - 0.06f * r);
                        };
                        const uint32_t hub = mb.vertex({centre.x, base, centre.y}, UP, glm::vec3(tone * 0.94f), VegetationMaterial::BARK);
                        std::vector<uint32_t> top;
                        for (size_t c = 0; c < corners.size(); ++c) {
                            // corners stand higher than the edges between them: an edge has a point of its own
                            for (const float t: {0.0f, 0.5f}) {
                                if (t > 0.0f && lod > 0) continue;
                                const glm::vec2 flat = glm::mix(corners[c], corners[(c + 1) % corners.size()], t) * (t > 0.0f ? rng.uniform(0.95f, 1.0f) : 0.96f);
                                const glm::vec2 p = lifted(flat);
                                const float r = glm::length(flat) / (0.5f * PITCH), y = base + curl * std::min(r * r, 2.2f) + glm::dot(tilt, flat);
                                const glm::vec2 out = glm::normalize(flat);
                                top.push_back(mb.vertex({p.x, y, p.y}, {-out.x * 0.35f, 1.0f, -out.y * 0.35f}, glm::vec3(tone), VegetationMaterial::BARK));
                            }
                        }
                        const auto count = static_cast<uint32_t>(top.size());
                        for (uint32_t c = 0; c < count; ++c) mb.triangle(hub, top[(c + 1) % count], top[c]);

                        // the broken edge
                        for (uint32_t c = 0; c < count && lod == 0; ++c) {
                            const glm::vec3 a = mb.mesh.vertices[top[c]].position, b = mb.mesh.vertices[top[(c + 1) % count]].position;
                            const glm::vec3 n = {0.5f * (a.x + b.x) - centre.x, 0.1f, 0.5f * (a.z + b.z) - centre.y};
                            const uint32_t v0 = mb.vertex(a, n, glm::vec3(tone * 0.62f), VegetationMaterial::BARK), v1 = mb.vertex(b, n, glm::vec3(tone * 0.62f), VegetationMaterial::BARK);
                            const uint32_t v2 = mb.vertex({glm::mix(a.x, centre.x, 0.06f), -0.03f, glm::mix(a.z, centre.y, 0.06f)}, n, glm::vec3(tone * 0.3f), VegetationMaterial::BARK);
                            const uint32_t v3 = mb.vertex({glm::mix(b.x, centre.x, 0.06f), -0.03f, glm::mix(b.z, centre.y, 0.06f)}, n, glm::vec3(tone * 0.3f), VegetationMaterial::BARK);
                            mb.triangle(v0, v1, v3);
                            mb.triangle(v0, v3, v2);
                        }
                    }
                }
            }
        }

        void buildRoots(MeshBuilder &mb, const RootPlate &plate, const TreeSpecies &species, Rng &rng, const uint32_t lod) {
            const RootFlare &flare = plate.flare;
            const auto noise = static_cast<uint32_t>(rng.uniform(0, 1e6f));
            const uint32_t steps = lod == 0 ? 15 : 7, sides = lod == 0 ? 7 : 4;

            // m above the root of the trunk: the ground (Plant::position is 0.25 m below it)
            constexpr float GROUND = 0.25f;

            // where a root begins (level: height of its middle, m) and where it comes out of the trunk or of a thicker root (m from there)
            struct Start {
                glm::vec2 at;
                float heading, inside, level;
            };

            // a root of a length outside (m). thick: radius (m), shoulder: how much higher it leaves the trunk (m), 0: a fork
            const auto grow = [&](const Start &start, const float length, const float thick, const float shoulder, const bool forks, const auto &fork) -> void {
                const float id = rng.uniform(0, 50.0f), shade = rng.uniform(0.46f, 0.58f), whole = start.inside + length;

                // the curve of the foot of the trunk goes on in it: high and wide at first, m until a third of that is left
                const float fade = 0.12f + 0.8f * shoulder;
                glm::vec2 at = start.at;
                float walked = 0;
                int32_t previous = -1;
                for (uint32_t i = 0; i <= steps; ++i) {
                    // short steps near the trunk
                    const float u = static_cast<float>(i) / static_cast<float>(steps), step = whole * std::pow(u, 1.35f) - walked;
                    walked += step;
                    const float s = std::max(walked - start.inside, 0.0f), t = s / length, high = std::exp(-s / fade);

                    // inside it climbs on and gets narrow, so that it runs out on the bark as a ridge
                    const float climb = std::min(std::exp((start.inside - walked) / fade), 2.1f), narrow = std::pow(std::max(climb, 1.0f), -1.5f);
                    const float turn = start.heading + 1.9f * t * calc::gradient_noise({2.3f * t, id, 0.5f}, noise) + 1.1f * t * calc::gradient_noise({7.0f * t, id, 3.5f}, noise);
                    const glm::vec2 way = {std::cos(turn), std::sin(turn)};
                    at += way * step;

                    // how much of it stands out of the ground: slowly less, thin where hardly anything of it is left
                    const float wave = calc::gradient_noise({3.6f * t, id, 6.5f}, noise);
                    const float out = glm::mix(1.05f, 0.40f, std::min(1.4f * t, 1.0f)) + 0.6f * wave * glm::smoothstep(0.1f, 0.35f, t);
                    const float seen = glm::mix(0.45f, 1.0f, glm::smoothstep(-0.10f, 0.45f, out));
                    const float radius = thick * std::pow(1.0f - 0.97f * t, 0.75f) * (shoulder > 0.0f ? 1.0f + 0.7f * high : 1.0f) * seen + 0.006f;
                    const float rise = shoulder * climb, settled = (out - 1.0f) * radius + 0.5f * rise - 0.17f * glm::smoothstep(0.6f, 1.0f, t);
                    const float middle = shoulder > 0.0f ? settled : glm::mix(start.level, settled, glm::smoothstep(0.0f, 0.3f, walked));
                    const glm::vec3 side = {-way.y, 0, way.x}, along = {way.x, 0, way.y};

                    // the bark of the trunk, outside it is worn and earthy
                    const glm::vec3 color = species.barkColor * glm::mix(shade, 0.85f, shoulder > 0.0f ? high : 0.0f);
                    const auto ring = static_cast<int32_t>(mb.mesh.vertices.size());
                    for (uint32_t k = 0; k < sides; ++k) {
                        const float a = 2 * PI * (static_cast<float>(k) + 0.5f) / static_cast<float>(sides);
                        const glm::vec3 n = side * std::cos(a) + UP * std::sin(a);

                        // knotty, flatter than wide except at the trunk
                        const float knot = 1.0f + 0.7f * calc::gradient_noise({11.0f * t, id + 1.6f * std::cos(a), 1.6f * std::sin(a)}, noise);
                        const glm::vec3 around = side * (std::cos(a) * 1.1f * radius * narrow) + UP * (std::sin(a) * (0.9f * radius + 0.5f * rise));
                        mb.vertex(glm::vec3(at.x, middle, at.y) + around * knot, n + along * (rise / fade * std::max(n.y, 0.0f)), color * (0.88f + 0.12f * n.y), VegetationMaterial::BARK);
                    }
                    for (uint32_t k = 0; previous >= 0 && k < sides; ++k) {
                        const uint32_t a0 = previous + k, a1 = previous + (k + 1) % sides, b0 = ring + k, b1 = ring + (k + 1) % sides;
                        mb.triangle(a0, b0, b1);
                        mb.triangle(a0, b1, a1);
                    }
                    previous = ring;
                    if (forks && i == steps / 2 + static_cast<uint32_t>(id) % 3) {
                        const float side2 = wave < 0 ? -1.0f : 1.0f;
                        const Start branch = {at - way * 0.03f, turn + side2 * rng.uniform(0.45f, 0.85f), 0.0f, middle};
                        fork(branch, length * (1.0f - t) * rng.uniform(0.6f, 1.0f), radius * rng.uniform(0.55f, 0.75f), 0.0f, false, fork);
                    }
                }
            };

            // the crests of the lobes
            std::vector<float> crests;
            constexpr uint32_t SAMPLES = 180;
            const auto wide = [&](const int32_t k) { return flare.factor(0.0f, 2 * PI * static_cast<float>(k) / SAMPLES); };
            for (int32_t k = 0; k < static_cast<int32_t>(SAMPLES); ++k) if (wide(k) > wide(k - 1) && wide(k) >= wide(k + 1)) crests.push_back(2 * PI * static_cast<float>(k) / SAMPLES);

            // one or two of them lead, some lobes have none, and thin ones come out between them
            const auto leader = static_cast<size_t>(rng.uniform(0, static_cast<float>(crests.size()) - 0.01f)), second = static_cast<size_t>(rng.uniform(0, static_cast<float>(crests.size()) - 0.01f));
            const auto root = [&](const float a, const float share) {
                const glm::vec3 way = plate.side * std::cos(a) + plate.up * std::sin(a);
                const float ground = flare.root * flare.factor(GROUND, a), thick = std::min(flare.root * 0.32f, 0.15f) * std::sqrt(share);
                const float length = std::clamp(9.0f * flare.root, 0.6f, 2.7f) * share;

                // too short: nothing but a stump beside the trunk
                if (length < 0.5f) return;
                const Start start = {glm::normalize(glm::vec2(way.x, way.z)) * (0.3f * ground), std::atan2(way.z, way.x), 0.7f * ground, 0.0f};
                grow(start, length, thick, std::min(0.9f * flare.root, 0.30f) * std::sqrt(share), share > 0.45f, grow);
            };
            for (size_t i = 0; i < crests.size(); ++i) {
                const float share = i == leader ? rng.uniform(0.85f, 1.0f) : i == second ? rng.uniform(0.6f, 0.9f) : rng.uniform(0.25f, 0.6f);
                if (i == leader || rng.uniform() < 0.8f) root(crests[i] + rng.uniform(-0.12f, 0.12f), share);
                if (rng.uniform() < 0.6f) root(crests[i] + rng.uniform(0.45f, 0.75f), rng.uniform(0.20f, 0.38f));
            }
        }

        float footRadius(const VegetationMesh &mesh, const float y) {
            // area inside of the cut, as the sum over the lines in which the triangles meet the plane
            float area = 0;
            for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
                std::array<glm::vec2, 2> line = {};
                uint32_t found = 0;
                bool falling = false;
                for (uint32_t k = 0; k < 3; ++k) {
                    const VegetationVertex &a = mesh.vertices[mesh.indices[i + k]], &b = mesh.vertices[mesh.indices[i + (k + 1) % 3]];
                    const bool wood = a.packed >> 30 == static_cast<uint32_t>(VegetationMaterial::BARK);
                    const float da = a.position.y - y, db = b.position.y - y;
                    if (!wood || (da >= 0) == (db >= 0)) continue;
                    const glm::vec3 p = glm::mix(a.position, b.position, da / (da - db));

                    // all lines run the same way around
                    line[da >= 0 ? 0 : 1] = {p.x, p.z};
                    falling = true;
                    ++found;
                }
                if (falling && found == 2) area += line[0].x * line[1].y - line[0].y * line[1].x;
            }
            return std::sqrt(std::abs(0.5f * area) / PI);
        }
    } // namespace mesh

    namespace {
        uint32_t speciesOf(const TreeArchetype archetype) {
            const auto &all = defaultSpecies();
            return static_cast<uint32_t>(std::ranges::find(all, archetype, &TreeSpecies::archetype) - all.begin());
        }
    } // namespace

    uint32_t moundSpecies(const MoundKind kind, const float foot) {
        static const uint32_t FIRST = speciesOf(TreeArchetype::MOUND);
        const uint32_t size = foot < MOUND_SIZES[0] ? 0 : foot < MOUND_SIZES[1] ? 1 : 2;
        return FIRST + 3 * static_cast<uint32_t>(kind) + size;
    }

    uint32_t mudPlatesSpecies() {
        static const uint32_t INDEX = speciesOf(TreeArchetype::MUD_PLATES);
        return INDEX;
    }
} // namespace merutilm::biome
