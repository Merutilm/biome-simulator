//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "TrunkParts.hpp"
#include "MeshBuilder.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <vector>

namespace merutilm::biome {
    using namespace mesh;

    namespace {
        // ---------------- meshes ----------------

        /**
         * What is left of a dead branch: a tapered, crooked stump with a torn end, radius 1 at the bark. Variants 0 and 1 are the
         * long thin ones of the needle trees, 2 and 3 short and thick.
         */
        void buildStub(MeshBuilder &mb, Rng &rng, const uint32_t variant, const uint32_t lod) {
            const bool thin = variant < 2;
            const uint32_t sides = lod == 0 ? 10 : lod == 1 ? 5 : 3, rings = lod == 0 ? 4 : lod == 1 ? 2 : 1;
            const float length = thin ? rng.uniform(9.0f, 17.0f) : rng.uniform(2.0f, 4.4f);
            const float rise = thin ? rng.uniform(-0.25f, 0.15f) : rng.uniform(0.15f, 0.7f), turn = rng.uniform(-0.25f, 0.25f);
            const float phase = rng.uniform(0, 2 * PI);
            const auto axis = [&](const float u) {
                const float z = u * length;
                return glm::vec3(turn * z * (0.4f + 0.6f * u), rise * z * (thin ? 0.5f + 0.5f * u : 1.0f), z);
            };

            // the foot lies in the wood, from there the collar rises out of the bark, flat at first and lit like the bark around it
            struct Collar {
                float z, radius, flat;
            };
            static constexpr std::array<Collar, 4> FULL = {{{-2.2f, 1.75f, 3.0f}, {-0.12f, 1.70f, 3.0f}, {0.10f, 1.32f, 1.6f}, {0.45f, 1.08f, 0.5f}}};
            static constexpr std::array<Collar, 2> COARSE = {{{-2.2f, 1.35f, 1.5f}, {0.0f, 1.35f, 1.5f}}};
            const std::span<const Collar> collar = lod == 0 ? std::span<const Collar>(FULL) : std::span<const Collar>(COARSE);
            const auto grown = [phase](const float a) { return 1.0f + 0.09f * std::sin(2.0f * a + phase) + 0.06f * std::sin(3.0f * a + 2.0f * phase); };
            const auto connect = [&](const uint32_t low, const uint32_t high) {
                for (uint32_t j = 0; j < sides; ++j) {
                    const uint32_t next = (j + 1) % sides;
                    mb.triangle(low + j, low + next, high + next);
                    mb.triangle(low + j, high + next, high + j);
                }
            };
            uint32_t previous = 0;
            const auto count = static_cast<uint32_t>(collar.size());
            for (uint32_t r = 0; r < count + rings; ++r) {
                const bool foot = r < count, last = r + 1 == count + rings;
                const float from = collar.back().z / length, u = foot ? 0.0f : glm::mix(from, 1.0f, static_cast<float>(r + 1 - count) / static_cast<float>(rings));
                const glm::vec3 centre = foot ? glm::vec3(0, rise * std::max(collar[r].z, 0.0f), collar[r].z) : axis(u);
                const float radius = foot ? collar[r].radius : (1.0f - (thin ? 0.55f : 0.35f) * u) * rng.uniform(0.92f, 1.08f);
                const auto first = static_cast<uint32_t>(mb.mesh.vertices.size());
                for (uint32_t j = 0; j < sides; ++j) {
                    const float a = 2.0f * PI * static_cast<float>(j) / static_cast<float>(sides);
                    const glm::vec3 n = {std::cos(a), std::sin(a), 0};

                    // the end is torn, not cut
                    const float torn = last ? rng.uniform(-0.45f, thin ? 1.6f : 0.75f) : 0.0f;
                    const float tone = (thin ? 0.62f : foot ? 0.85f : 0.72f) * rng.uniform(0.9f, 1.1f);
                    mb.vertex(centre + radius * grown(a) * n + glm::vec3(0, 0.3f * torn, torn), n + glm::vec3(0, 0, foot ? collar[r].flat : 0.0f), glm::vec3(tone), VegetationMaterial::BARK);
                }
                if (r > 0) connect(previous, first);
                previous = first;
            }

            // weathered wood inside: a dark rim, brown rings and a heart that has rotted out
            const glm::vec3 end = axis(1.0f), way = glm::normalize(end - axis(0.9f));
            const auto ring = [&](const float share, const float depth, const glm::vec3 color) {
                const auto first = static_cast<uint32_t>(mb.mesh.vertices.size());
                for (uint32_t j = 0; j < sides; ++j) {
                    const glm::vec3 rim = mb.mesh.vertices[previous + j].position;
                    const float rough = share < 1.0f ? rng.uniform(-0.18f, 0.18f) : 0.0f;
                    mb.vertex(glm::mix(end, rim, share) - way * (depth + rough), way + 0.4f * glm::normalize(end - rim), color * rng.uniform(0.85f, 1.15f), VegetationMaterial::BARK);
                }
                return first;
            };
            uint32_t inner = ring(1.0f, 0.0f, {0.52f, 0.49f, 0.46f});
            if (lod == 0) {
                const uint32_t sapwood = ring(0.66f, 0.12f, {0.74f, 0.66f, 0.56f});
                connect(inner, sapwood);
                inner = sapwood;
            }
            const uint32_t heart = mb.vertex(end - 0.5f * way, way, glm::vec3(0.26f, 0.23f, 0.21f), VegetationMaterial::BARK);
            for (uint32_t j = 0; j < sides; ++j) mb.triangle(heart, inner + j, inner + (j + 1) % sides);
        }

        /** The scar of a branch the tree has lost, about 1 in radius: bark has grown around it as a lip, the wood in the middle has rotted. */
        void buildKnot(MeshBuilder &mb, Rng &rng, const uint32_t variant, const uint32_t lod) {
            struct Ring {
                float radius, height, shade;
            };

            // from the hollow over the lip down into the bark
            static constexpr std::array<Ring, 8> FULL = {{{0.0f, 0.05f, 0.10f}, {0.26f, 0.05f, 0.13f}, {0.40f, 0.11f, 0.26f}, {0.52f, 0.25f, 0.62f},
                                                          {0.68f, 0.32f, 0.88f}, {0.88f, 0.23f, 0.95f}, {1.12f, 0.07f, 1.0f}, {1.35f, -0.20f, 1.0f}}};
            static constexpr std::array<Ring, 5> COARSE = {{{0.0f, 0.05f, 0.11f}, {0.38f, 0.10f, 0.25f}, {0.66f, 0.31f, 0.85f}, {1.05f, 0.10f, 1.0f}, {1.35f, -0.20f, 1.0f}}};
            const uint32_t sides = lod == 0 ? 12 : 7;
            const std::span<const Ring> rings = lod == 0 ? std::span<const Ring>(FULL) : std::span<const Ring>(COARSE);

            // eyes that are wider than high, round ones and closed slits
            static constexpr std::array<glm::vec2, 4> SHAPES = {{{1.0f, 1.0f}, {1.25f, 0.80f}, {0.72f, 1.25f}, {1.05f, 0.95f}}};
            const glm::vec2 stretch = SHAPES[variant % 4];
            const float closed = variant == 2 ? 0.45f : 1.0f, phase = rng.uniform(0, 2 * PI);
            const auto place = [&](const Ring &ring, const float a) {
                const float inside = ring.radius < 0.5f ? closed : 1.0f;
                const float wave = 1.0f + 0.10f * std::sin(2.0f * a + phase) + 0.07f * std::sin(3.0f * a + 2.0f * phase);
                const float lip = 1.0f + 0.28f * std::sin(a + phase) + 0.12f * std::sin(4.0f * a + phase);
                return glm::vec3(ring.radius * wave * std::cos(a) * stretch.x * inside, ring.radius * wave * std::sin(a) * stretch.y, ring.height * (ring.height > 0.2f ? lip : 1.0f));
            };
            uint32_t previous = 0;
            for (size_t r = 0; r < rings.size(); ++r) {
                const auto first = static_cast<uint32_t>(mb.mesh.vertices.size());
                for (uint32_t j = 0; j < sides; ++j) {
                    const float a = 2.0f * PI * static_cast<float>(j) / static_cast<float>(sides);
                    const glm::vec3 around = place(rings[r], a + 0.05f) - place(rings[r], a - 0.05f);
                    const glm::vec3 out = place(rings[std::min(r + 1, rings.size() - 1)], a) - place(rings[r > 0 ? r - 1 : 0], a);
                    glm::vec3 n = r == 0 ? glm::vec3(0, 0, 1) : glm::cross(out, around);
                    if (n.z < 0) n = -n;
                    mb.vertex(place(rings[r], a), n + glm::vec3(0, 0, 1e-4f), glm::vec3(rings[r].shade) * rng.uniform(0.92f, 1.05f), VegetationMaterial::BARK);
                }
                for (uint32_t j = 0; r > 0 && j < sides; ++j) {
                    const uint32_t next = (j + 1) % sides;
                    mb.triangle(previous + j, first + j, first + next);
                    if (r > 1) mb.triangle(previous + j, first + next, previous + next);
                }
                previous = first;
            }
        }

        /** How a kind of bracket fungus is coloured, from the wood to the rim, and how thick it is. */
        struct ShelfStyle {
            std::array<glm::vec3, 4> zones;
            float thick;

            // how much the zones differ
            float banded;
        };

        /** A single shelf of a bracket fungus. across: its breadth lies along this. */
        void addShelf(MeshBuilder &mb, Rng &rng, const uint32_t lod, const ShelfStyle &style, const glm::vec3 at, const glm::vec3 out, const glm::vec3 up, const float size) {
            const glm::vec3 across = glm::normalize(glm::cross(up, out));
            const uint32_t turns = lod == 0 ? 11 : lod == 1 ? 5 : 3;

            // from the bark over the top, each year a step lower, around the thick rim and along the underside back to the bark; shade: of the grooves
            struct Ring {
                float reach, height, shade;
            };
            static constexpr std::array<Ring, 15> FULL = {{{0.0f, 0.66f, 0.70f}, {0.14f, 0.50f, 0.85f}, {0.34f, 0.440f, 1.0f}, {0.39f, 0.385f, 0.66f}, {0.58f, 0.330f, 1.05f}, {0.63f, 0.275f, 0.66f},
                                                           {0.79f, 0.215f, 1.05f}, {0.84f, 0.165f, 0.75f}, {0.95f, 0.100f, 1.0f}, {1.0f, 0.02f, 1.05f}, {0.99f, -0.07f, 1.0f}, {0.92f, -0.125f, 1.0f},
                                                           {0.60f, -0.150f, 0.92f}, {0.28f, -0.230f, 0.75f}, {0.0f, -0.48f, 0.50f}}};
            static constexpr std::array<Ring, 6> COARSE = {{{0.0f, 0.60f, 0.75f}, {0.50f, 0.36f, 0.9f}, {0.94f, 0.11f, 0.95f}, {1.0f, -0.03f, 1.0f}, {0.88f, -0.13f, 0.95f}, {0.0f, -0.44f, 0.55f}}};
            const std::span<const Ring> rings = lod == 0 ? std::span<const Ring>(FULL) : std::span<const Ring>(COARSE);
            const float deep = size * rng.uniform(0.70f, 1.05f), light = rng.uniform(0.8f, 1.15f), phase = rng.uniform(0, 2 * PI), droop = rng.uniform(-0.03f, 0.12f);
            const float waves = rng.uniform(0.05f, 0.14f), tilt = rng.uniform(-0.12f, 0.12f), sunk = 0.005f + 0.25f * size;
            const auto place = [&](const Ring &ring, const float a) {
                const float wave = 1.0f + waves * std::sin(2.0f * a + phase) + 0.5f * waves * std::sin(5.0f * a + 2.0f * phase);
                const float reach = ring.reach * wave, height = (ring.height * style.thick - droop * ring.reach * ring.reach) + 0.035f * ring.reach * std::sin(3.0f * a + 1.7f * phase);

                // arched above, broad below; the foot of the shelf lies in the wood
                const float breadth = wave * (ring.height > 0.0f ? std::max(std::pow(ring.reach, 0.55f), 0.20f) : std::max(ring.reach, 0.80f));
                return at + across * (size * breadth * std::cos(a)) + out * (deep * reach * std::sin(a) - sunk) + up * (size * (height + tilt * std::cos(a)));
            };
            constexpr glm::vec3 PALE = {0.34f, 0.29f, 0.215f};
            uint32_t previous = 0;
            for (size_t r = 0; r < rings.size(); ++r) {
                const Ring &ring = rings[r], &before = rings[r > 0 ? r - 1 : 0], &after = rings[std::min(r + 1, rings.size() - 1)];
                const float rise = (after.height - before.height) * style.thick, run = after.reach - before.reach;

                // the last ring that looks up is the rim: from there on it is pale
                const bool under = ring.height < 0.0f;
                const float u = std::min(ring.reach, 1.0f) * 2.999f;
                const glm::vec3 top = glm::mix(style.zones[static_cast<size_t>(u)], style.zones[static_cast<size_t>(u) + 1], glm::smoothstep(0.35f, 0.65f, u - std::floor(u)));
                const glm::vec3 color = (under ? PALE : top) * (under ? ring.shade : 1.0f + style.banded * (ring.shade - 1.0f)) * light;
                const auto first = static_cast<uint32_t>(mb.mesh.vertices.size());
                for (uint32_t j = 0; j <= turns; ++j) {
                    const float a = PI * static_cast<float>(j) / static_cast<float>(turns);
                    const glm::vec3 radial = glm::normalize(across * std::cos(a) + out * (std::sin(a) + 0.15f));
                    mb.vertex(place(ring, a), glm::normalize(radial * -rise + up * (run + 1e-4f)), color * rng.uniform(0.90f, 1.10f), VegetationMaterial::FLESH);
                }
                for (uint32_t j = 0; r > 0 && j < turns; ++j) {
                    mb.triangle(previous + j, first + j, first + j + 1);
                    mb.triangle(previous + j, first + j + 1, previous + j + 1);
                }
                previous = first;
            }
        }

        /** A leaf of a climber: a quad with the corners of a leaf card; the shader picks a cell of the atlas for it. */
        void addSingleLeaf(MeshBuilder &mb, const glm::vec3 foot, const glm::vec3 along, const glm::vec3 face, const glm::vec3 shading, const float size,
                           const glm::vec3 color) {
            const glm::vec3 across = glm::normalize(glm::cross(along, face)) * (0.5f * size);
            const glm::vec3 low = foot - along * (0.03f * size), high = low + along * size;
            const uint32_t a = mb.leafVertex(low - across, shading, color * 0.9f, 0, 0);
            const uint32_t b = mb.leafVertex(low + across, shading, color * 0.9f, 1, 0);
            const uint32_t c = mb.leafVertex(high + across, shading, color * 1.05f, 2, 0);
            const uint32_t d = mb.leafVertex(high - across, shading, color * 1.05f, 3, 0);
            mb.triangle(a, b, c);
            mb.triangle(a, c, d);
        }

        /** A thin crooked tube through points, the bark brown. */
        void addStem(MeshBuilder &mb, const std::span<const glm::vec3> points, const float radius, const uint32_t sides, const glm::vec3 color) {
            uint32_t previous = 0;
            for (size_t k = 0; k < points.size(); ++k) {
                const glm::vec3 along = glm::normalize(points[std::min(k + 1, points.size() - 1)] - points[k > 0 ? k - 1 : 0]);
                const glm::vec3 side = glm::normalize(glm::cross(along, glm::vec3(0.11f, 0.13f, 0.98f))), up = glm::cross(side, along);
                const auto first = static_cast<uint32_t>(mb.mesh.vertices.size());
                for (uint32_t j = 0; j < sides; ++j) {
                    const float a = 2.0f * PI * static_cast<float>(j) / static_cast<float>(sides);
                    const glm::vec3 n = side * std::cos(a) + up * std::sin(a);
                    mb.vertex(points[k] + n * radius, n, color, VegetationMaterial::BARK);
                }
                for (uint32_t j = 0; k > 0 && j < sides; ++j) {
                    const uint32_t next = (j + 1) % sides;
                    mb.triangle(previous + j, first + j, first + next);
                    mb.triangle(previous + j, first + next, previous + next);
                }
                previous = first;
            }
        }

        /** A panel of climbers, CLIMBER_HEIGHT high, flat: x along the bark, z away from it. The stems meet those of the next panel. */
        void buildClimber(MeshBuilder &mb, Rng &rng, const uint32_t lod) {
            constexpr uint32_t LEAVES = 46;
            static constexpr std::array<uint32_t, 3> STEP = {1, 2, 6};
            const uint32_t pieces = lod == 0 ? 6 : lod == 1 ? 3 : 1;
            const std::array<float, 2> swing = {rng.uniform(0.02f, 0.07f), rng.uniform(-0.10f, -0.04f)};
            const auto stemAt = [&](const uint32_t stem, const float u) {
                return glm::vec3(swing[stem] * std::sin(PI * u) + 0.02f * std::sin(2.0f * PI * u + static_cast<float>(stem)) * std::sin(PI * u), u * CLIMBER_HEIGHT, 0.006f);
            };
            for (uint32_t stem = 0; stem < (lod == 0 ? 2u : 1u); ++stem) {
                std::vector<glm::vec3> points;
                for (uint32_t k = 0; k <= pieces; ++k) points.push_back(stemAt(stem, static_cast<float>(k) / static_cast<float>(pieces)));
                addStem(mb, points, stem == 0 ? 0.009f : 0.006f, 3, glm::vec3(0.80f));
            }
            for (uint32_t k = 0; k < LEAVES; ++k) {
                const float u = (static_cast<float>(k) + rng.uniform()) / LEAVES;

                // most of them near the stems
                const float off = rng.uniform(-1, 1), aside = 0.21f * off * std::abs(off) + (off > 0 ? 0.02f : -0.02f);
                const glm::vec3 foot = stemAt(k % 2, u) + glm::vec3(aside, rng.uniform(-0.03f, 0.03f), rng.uniform(0.012f, 0.035f));

                // they hang like shingles and turn away from the bark
                const glm::vec3 along = glm::normalize(glm::vec3(rng.uniform(-0.75f, 0.75f) + 2.0f * aside, rng.uniform(-1.0f, -0.35f), rng.uniform(0.12f, 0.6f)));
                glm::vec3 face = glm::vec3(rng.uniform(-0.35f, 0.35f), rng.uniform(0.2f, 0.7f), 1.0f);
                face = glm::normalize(face - along * glm::dot(face, along));
                const float size = rng.uniform(0.060f, 0.110f) * std::sqrt(static_cast<float>(STEP[lod]));
                const glm::vec3 color = glm::vec3(0.115f, 0.235f, 0.070f) * rng.uniform(0.75f, 1.30f) * glm::vec3(rng.uniform(0.9f, 1.25f), 1, 1);
                if (k % STEP[lod] == 0) addSingleLeaf(mb, foot, along, face, glm::normalize(face + glm::vec3(0, 0, 0.6f)), size, color);
            }
        }

        /** A liana of LIANA_LENGTH that hangs from the origin: a crooked rope or two that wind around each other, here and there leaves. */
        void buildLiana(MeshBuilder &mb, Rng &rng, const uint32_t variant, const uint32_t lod) {
            const uint32_t pieces = lod == 0 ? 26 : lod == 1 ? 13 : 7, sides = lod == 0 ? 5 : 3;
            const uint32_t ropes = variant == 1 ? 2 : 1;
            const float thick = rng.uniform(0.013f, 0.028f), phase = rng.uniform(0, 2 * PI), swing = rng.uniform(0.10f, 0.28f);
            const auto ropeAt = [&](const uint32_t rope, const float u) {
                const float held = std::sin(PI * std::min(u * 1.4f, 0.5f)), y = u * LIANA_LENGTH;
                const glm::vec3 way = {swing * std::sin(1.1f * y + phase) + 0.05f * std::sin(3.7f * y), -y, swing * std::cos(0.8f * y + 2.0f * phase) + 0.05f * std::sin(4.3f * y + phase)};
                const float wind = 2.6f * y + PI * static_cast<float>(rope);
                const glm::vec3 aside = ropes > 1 ? 1.15f * thick * glm::vec3(std::cos(wind), 0, std::sin(wind)) : glm::vec3(0);
                return glm::vec3(way.x * held, way.y, way.z * held) + aside;
            };
            for (uint32_t rope = 0; rope < ropes; ++rope) {
                std::vector<glm::vec3> points;
                for (uint32_t k = 0; k <= pieces; ++k) points.push_back(ropeAt(rope, static_cast<float>(k) / static_cast<float>(pieces)));
                addStem(mb, points, thick * (lod == 2 ? 1.3f : 1.0f), sides, glm::vec3(rng.uniform(0.8f, 1.1f)));
            }
            const uint32_t leaves = 26 + 8 * (variant % 3), step = lod == 0 ? 1 : lod == 1 ? 2 : 5;
            for (uint32_t k = 0; k < leaves; ++k) {
                // in tufts
                const float u = std::clamp((std::floor(static_cast<float>(k) / 5.0f) + 0.5f + rng.uniform(-0.22f, 0.22f)) * 5.0f / static_cast<float>(leaves), 0.03f, 0.98f);
                const float a = rng.uniform(0, 2 * PI);
                const glm::vec3 out = {std::cos(a), 0, std::sin(a)};
                const glm::vec3 along = glm::normalize(out + glm::vec3(0, rng.uniform(-1.2f, 0.1f), 0));
                const glm::vec3 raw = glm::vec3(0, 1, 0) + 0.5f * out;
                const glm::vec3 face = glm::normalize(raw - along * glm::dot(raw, along));
                const float size = rng.uniform(0.11f, 0.20f) * std::sqrt(static_cast<float>(step));
                const glm::vec3 color = glm::vec3(0.13f, 0.28f, 0.075f) * rng.uniform(0.75f, 1.3f);
                if (k % step == 0) addSingleLeaf(mb, ropeAt(0, u) + out * thick, along, face, face, size, color);
            }
        }

        /** Between 0 and 1, of a number of a tree. */
        struct Lots {
            uint32_t state;

            float next() {
                state = state * 747796405u + 2891336453u;
                const uint32_t w = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
                return static_cast<float>(((w >> 22u) ^ w) >> 8) / 16777216.0f;
            }

            float range(const float from, const float to) { return from + (to - from) * next(); }

            uint8_t variant() { return static_cast<uint8_t>(next() * 3.999f); }
        };

        /** How the radius of the trunk changes per metre at a height, toward an angle. */
        float slopeAt(const TrunkForm &form, const float low, const float high, const float angle) {
            return (form.surface(high, angle).radius - form.surface(low, angle).radius) / (high - low);
        }

        /** On the bark at a height, toward an angle. */
        glm::vec3 barkAt(const TrunkForm &form, const float y, const float angle) {
            const TrunkForm::Point there = form.surface(y, angle);
            return there.at + there.radius * glm::vec3(std::sin(angle), 0, std::cos(angle));
        }

        /** Strands of climbers from the ground up one side of the trunk. */
        void addClimbers(std::vector<TreePart> &parts, const TrunkForm &form, Lots &lots, const bool broad) {
            constexpr uint32_t MOST = 14;
            const uint32_t strands = 1 + static_cast<uint32_t>(lots.next() * 2.999f);
            const float reach = form.trunk.back().at.y, side = lots.range(0, 2 * PI);
            uint32_t left = MOST;
            for (uint32_t s = 0; s < strands; ++s) {
                const float top = std::min(glm::mix(2.0f, 0.9f * std::max(form.clear, 2.5f), std::sqrt(lots.next())), reach - 0.5f);
                const float full = broad ? lots.range(1.5f, 2.0f) : lots.range(0.85f, 1.15f);
                const float gap = 0.30f * full;
                float angle = side, y = -0.12f;
                while (left > 0 && y < top) {
                    // bare stems at the foot, thin shoots at the top
                    const float share = std::clamp((y + 0.1f) / std::max(top, 1.0f), 0.0f, 1.0f);
                    const float size = full * std::min(glm::mix(0.55f, 1.0f, glm::smoothstep(0.0f, 0.25f, share)), glm::mix(1.0f, 0.5f, glm::smoothstep(0.75f, 1.0f, share)));
                    const float height = CLIMBER_HEIGHT * size;
                    const float turn = angle + static_cast<float>(s) * gap / std::max(form.surface(y + height, angle).radius, 0.12f) * (s % 2 ? 1.0f : -0.5f);
                    const TrunkForm::Point there = form.surface(y, turn);
                    parts.push_back({.part = TrunkPart::CLIMBER, .variant = lots.variant(), .broad = broad, .local = {there.at.x, y, there.at.z}, .angle = turn, .size = size,
                                     .radius = there.radius, .slope = slopeAt(form, y, y + height, turn), .tint = lots.range(0.85f, 1.15f)});
                    --left;
                    y += height * 0.94f;
                    angle += lots.range(-0.09f, 0.09f) / std::max(there.radius, 0.2f) * 0.6f;
                }
            }
        }
    } // namespace

    void addBrackets(VegetationMesh &mesh, const uint32_t seed, const uint32_t lod, const glm::vec3 at, const glm::vec3 out, const glm::vec3 up, const float size,
                     const float radius, const bool lying) {
        MeshBuilder mb;
        std::swap(mb.mesh, mesh);
        Rng rng(seed);

        // old tinder fungi, red-belted ones, thin ones with many zones
        static constexpr std::array<ShelfStyle, 3> STYLES = {{{{{{0.060f, 0.055f, 0.050f}, {0.095f, 0.080f, 0.066f}, {0.140f, 0.108f, 0.078f}, {0.255f, 0.205f, 0.145f}}}, 1.15f, 1.0f},
                                                              {{{{0.052f, 0.043f, 0.038f}, {0.085f, 0.050f, 0.036f}, {0.200f, 0.088f, 0.040f}, {0.330f, 0.250f, 0.145f}}}, 1.0f, 0.8f},
                                                              {{{{0.085f, 0.070f, 0.056f}, {0.140f, 0.105f, 0.073f}, {0.115f, 0.090f, 0.072f}, {0.320f, 0.275f, 0.205f}}}, 0.55f, 1.5f}}};
        const ShelfStyle &style = STYLES[static_cast<size_t>(rng.uniform(0, 2.999f))];
        const uint32_t shelves = 3 + static_cast<uint32_t>(rng.uniform(0, 4.99f));
        const glm::vec3 across = glm::normalize(glm::cross(up, out)), row = lying ? across : up, beside = lying ? up : across;
        float y = 0;
        for (uint32_t k = 0; k < shelves; ++k) {
            // one or two are old and large, most are small
            const float lot = rng.uniform(), own = size * (k == 0 ? rng.uniform(0.095f, 0.145f) : glm::mix(0.028f, 0.115f, lot * lot));

            // scattered over the bark, which bends away to the sides
            const float aside = size * rng.uniform(-0.11f, 0.11f) * (k == 0 ? 0.3f : 1.0f);
            const glm::vec3 place = at + row * y + beside * aside - out * (aside * aside / (2.0f * radius));
            addShelf(mb, rng, lod, style, place, glm::normalize(out + beside * (0.6f * aside / radius)), glm::normalize(up + 0.14f * across * rng.uniform(-1, 1)), own);

            // here two side by side, there a gap
            y += own * (rng.uniform() < 0.3f ? rng.uniform(0.15f, 0.45f) : rng.uniform(0.7f, 2.2f));
        }
        std::swap(mb.mesh, mesh);
    }

    VegetationMesh generatePart(const TrunkPart part, const uint32_t variant, const uint32_t seed, const uint32_t lod) {
        MeshBuilder mb;
        Rng rng(seed);
        switch (part) {
            case TrunkPart::STUB: buildStub(mb, rng, variant, lod); break;
            case TrunkPart::KNOT: buildKnot(mb, rng, variant, lod); break;
            case TrunkPart::BRACKETS: addBrackets(mb.mesh, seed, lod, glm::vec3(0), {0, 0, 1}, {0, 1, 0}, 1.0f, 0.2f, false); break;
            case TrunkPart::CLIMBER: buildClimber(mb, rng, lod); break;
            case TrunkPart::LIANA: buildLiana(mb, rng, variant, lod); break;
            default: break;
        }
        mb.mesh.castsShadow = part == TrunkPart::STUB || part == TrunkPart::BRACKETS;
        mb.mesh.height = mb.mesh.radius = 1.0f;
        return std::move(mb.mesh);
    }

    std::vector<TreePart> partsOf(const TreeSpecies &species, const TrunkForm &form, const uint32_t treeSeed, const float damp, const float temperature) {
        std::vector<TreePart> parts;
        const bool needles = species.archetype == TreeArchetype::CONIFER || species.needleLeaves;
        if (form.trunk.size() < 2 || species.seaFloor || species.stems != 1 || (!needles && species.archetype != TreeArchetype::SPACE_COLONIZATION)) return parts;
        Lots lots{treeSeed};
        const bool dead = species.leafless;
        const float age = std::pow(lots.next(), 2.0f), root = std::max(form.flare.root, 0.05f), top = form.trunk.back().at.y;
        const float clear = std::clamp(form.clear, 1.5f, std::max(top, 1.6f));

        // dead branches below the crown
        const uint32_t stubs = needles ? 4 + static_cast<uint32_t>(lots.next() * 5.99f) : dead ? 3 + static_cast<uint32_t>(lots.next() * 2.99f) : lots.next() < 0.35f ? 1 : 0;
        for (uint32_t k = 0; k < stubs; ++k) {
            const float lowest = needles ? 1.1f : 1.8f;
            const float y = std::min(glm::mix(lowest, std::max(needles ? std::max(clear, 4.0f) : clear, lowest + 0.5f), lots.next()), top - 0.3f);
            const float angle = lots.range(0, 2 * PI);
            const float size = needles ? lots.range(0.010f, 0.022f) : std::min(root * lots.range(0.22f, 0.36f), 0.13f);
            parts.push_back({.part = TrunkPart::STUB, .variant = static_cast<uint8_t>((needles ? 0 : 2) + (lots.next() < 0.5f ? 1 : 0)), .local = barkAt(form, y, angle), .angle = angle,
                             .size = size, .tint = lots.range(0.85f, 1.1f)});
        }

        // scars of the ones that are gone
        const uint32_t knots = needles || dead ? 0 : static_cast<uint32_t>(std::pow(lots.next(), 1.4f) * 4.4f);
        for (uint32_t k = 0; k < knots; ++k) {
            const float y = std::min(lots.range(0.8f, std::min(6.0f, std::max(clear, 2.5f))), top - 0.3f), angle = lots.range(0, 2 * PI);
            const TrunkForm::Point there = form.surface(y, angle);
            const float size = std::min(lots.range(0.055f, 0.12f), 0.48f * there.radius);
            parts.push_back({.part = TrunkPart::KNOT, .variant = lots.variant(), .local = {there.at.x, y, there.at.z}, .angle = angle, .size = size, .radius = there.radius,
                             .slope = slopeAt(form, y - 0.2f, y + 0.2f, angle), .tint = lots.range(0.9f, 1.05f)});
        }

        // fungi on wood that rots. At most one of twelve living trees
        const float rotten = dead ? 0.5f : needles ? 0.03f : std::min(0.025f + 0.15f * damp * age + (species.birchBark ? 0.02f : 0.0f), 0.2f);
        if (damp > 0.15f && lots.next() < rotten) {
            const uint32_t groups = 1 + static_cast<uint32_t>(lots.next() * 2.999f);
            const float side = lots.range(0, 2 * PI);
            float y = lots.range(0.35f, 1.8f);
            for (uint32_t k = 0; k < groups; ++k) {
                const float angle = side + lots.range(-0.6f, 0.6f);
                if (y < std::min(6.0f, top - 0.6f)) {
                    parts.push_back({.part = TrunkPart::BRACKETS, .variant = lots.variant(), .local = barkAt(form, y, angle), .angle = angle, .size = lots.range(0.75f, 1.35f),
                                     .tint = lots.range(0.8f, 1.15f)});
                }
                y += lots.range(0.45f, 1.5f);
            }
        }

        const bool jungle = temperature > 18.0f && damp > 0.6f;
        const float climbing = lots.next();
        if (!dead && !needles && (jungle ? climbing < 0.35f : damp > 0.35f && temperature > 3.0f && climbing < 0.14f)) addClimbers(parts, form, lots, jungle && lots.next() < 0.7f);

        if (jungle && !needles && !form.limbs.empty() && lots.next() < 0.45f) {
            const uint32_t lianas = 1 + static_cast<uint32_t>(lots.next() * 3.99f);
            for (uint32_t k = 0; k < lianas; ++k) {
                const TrunkForm::Point &limb = form.limbs[std::min(static_cast<size_t>(lots.next() * static_cast<float>(form.limbs.size())), form.limbs.size() - 1)];

                // some have rooted in the ground, the others end above it
                const bool rooted = lots.next() < 0.5f;
                const float length = limb.at.y * (rooted ? 1.0f : lots.range(0.40f, 0.82f)) + (rooted ? 0.8f : 0.0f);
                if (length > 2.5f) {
                    parts.push_back({.part = TrunkPart::LIANA, .variant = lots.variant(), .broad = true, .local = limb.at - glm::vec3(0, 0.5f * limb.radius, 0), .angle = lots.range(0, 2 * PI),
                                     .size = lots.range(0.8f, 1.3f), .radius = -std::min(length, 15.0f), .tint = lots.range(0.85f, 1.1f)});
                }
            }
        }
        return parts;
    }
} // namespace merutilm::biome
