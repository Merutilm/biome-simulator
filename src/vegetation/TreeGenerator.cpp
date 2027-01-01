//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// Procedural trees. Branching: Space Colonization (Runions, Lane, Prusinkiewicz 2007) inside a crown envelope, or
// rule-based models where it fits better (conifer whorls, palm, giant mushroom). Wood: pipe-model radii, tubes with
// parallel-transport frames along branch chains. Leaves: small opaque polygons (no alpha test: RT shadows stay opaque).

#include "TreeGenerator.hpp"
#include "NestPlacement.hpp"
#include "GroundMeshes.hpp"
#include "MeshBuilder.hpp"
#include "SnowMesh.hpp"
#include "TraceMeshes.hpp"
#include "WaterWeed.hpp"
#include "TrunkForm.hpp"
#include "TrunkParts.hpp"
#include "TwigMesh.hpp"
#include "terrain/Density.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <random>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace merutilm::biome {
    using namespace mesh;

    namespace {
        // ---------------- space colonization ----------------

        bool insideCrown(const TreeSpecies &s, const glm::vec3 p, const float height) {
            const float base = height * s.crownBase;
            const float radius = height * s.crownRadius;
            const float h = height - base;
            const float y = (p.y - base) / h; // 0 .. 1 inside the crown band
            if (y < 0 || y > 1) return false;
            const float r = glm::length(glm::vec2(p.x, p.z)) / radius;
            switch (s.crownShape) {
                case CrownShape::ELLIPSOID: return r * r + (2 * y - 1) * (2 * y - 1) <= 1;
                case CrownShape::UMBRELLA: // flat-topped wide cap in the upper part
                    return y > 0.55f && r * r + std::pow((y - 0.8f) / 0.25f, 2.0f) <= 1;

                // widest in the lower third, the top runs out into a rounded tip
                case CrownShape::COLUMN: return r <= 0.72f * std::pow(std::sin(PI * std::pow(y, 0.65f)), 0.8f);
                case CrownShape::DOME: return r * r + y * y <= 1; // shrub: widest at the ground
                case CrownShape::TIERS: break;
            }
            return false;
        }

        /** Flat pad of foliage at the end of a bough. */
        struct Pad {
            glm::vec3 centre;
            float radius;
            float depth;
        };

        /** The pads of a crown of TIERS from the lowest to the one on the top, wound around the trunk with gaps between them. */
        std::vector<Pad> crownPads(const TreeSpecies &s, Rng &rng, const float height) {
            const int32_t count = 7 + static_cast<int32_t>(rng.uniform(0, 3));
            const float radius = height * s.crownRadius;
            float angle = rng.uniform(0, 2 * PI);
            std::vector<Pad> pads;
            for (int32_t i = 0; i < count; ++i) {
                const float u = static_cast<float>(i) / static_cast<float>(count - 1);
                const float size = radius * glm::mix(0.60f, 0.58f, u) * rng.uniform(0.8f, 1.15f);
                const float depth = 0.36f * size;
                const float out = i + 1 == count ? 0.0f : (radius - size) * glm::mix(1.0f, 0.55f, u) * rng.uniform(0.75f, 1.05f);
                const float y = glm::mix(height * s.crownBase + depth, height - depth, std::clamp(u + rng.uniform(-0.04f, 0.04f), 0.0f, 1.0f));
                pads.push_back({{out * std::cos(angle), y, out * std::sin(angle)}, size, depth});

                // near the golden angle: no pad lies right above another
                angle += 2.4f + rng.uniform(-0.45f, 0.45f);
            }
            return pads;
        }

        Skeleton spaceColonization(const TreeSpecies &s, Rng &rng, const float height) {
            Skeleton sk;
            const float segment = s.segment;
            const float influence = s.influence * segment;
            const float kill = s.kill * segment;

            std::vector<glm::vec3> attractors;
            const float extent = height * s.crownRadius;
            const bool tiers = s.crownShape == CrownShape::TIERS;
            const std::vector<Pad> pads = tiers ? crownPads(s, rng, height) : std::vector<Pad>{};
            for (const Pad &pad: pads) {
                for (uint32_t i = 0; i < s.attractors / static_cast<uint32_t>(pads.size()); ++i) {
                    attractors.push_back(pad.centre + rng.unitVector() * std::cbrt(rng.uniform(0, 1)) *
                                                              glm::vec3(pad.radius, pad.depth, pad.radius));
                }
            }
            while (!tiers && static_cast<uint32_t>(attractors.size()) < s.attractors) {
                const glm::vec3 p = {rng.uniform(-extent, extent), rng.uniform(height * s.crownBase, height),
                                     rng.uniform(-extent, extent)};
                if (insideCrown(s, p, height)) attractors.push_back(p);
            }

            // trunk: straight with a little wander until it reaches the attractor cloud
            int32_t tip = sk.add({0, 0, 0}, -1);
            glm::vec3 lean = glm::vec3(rng.uniform(-0.08f, 0.08f), 1, rng.uniform(-0.08f, 0.08f));
            auto nearAttractor = [&](const glm::vec3 p) {
                for (const glm::vec3 &a: attractors)
                    if (glm::distance(a, p) < influence) return true;
                return false;
            };
            if (s.stems > 1) {
                // shrub: stems fan out from the root, a few segments each, then colonization takes over
                for (uint32_t stem = 0; stem < s.stems; ++stem) {
                    const float angle = (static_cast<float>(stem) + rng.uniform(-0.3f, 0.3f)) * 6.2831853f /
                                        static_cast<float>(s.stems);
                    const glm::vec3 dir =
                            glm::normalize(glm::vec3(std::cos(angle) * 0.55f, 1, std::sin(angle) * 0.55f));
                    int32_t stemTip = 0;
                    for (int32_t k = 0; k < 3; ++k) {
                        stemTip = sk.add(sk.nodes[stemTip].position + glm::normalize(dir + rng.unitVector() * 0.1f) * segment,
                                         stemTip);
                    }
                }
                tip = static_cast<int32_t>(sk.nodes.size()) - 1;
            }

            // the boughs of the pads leave a trunk that winds a little and reaches the uppermost one
            const float swing = rng.uniform(0.25f, 0.6f), turn = rng.uniform(0, 2 * PI);
            while (tiers && sk.nodes[tip].position.y < pads.back().centre.y - pads.back().depth) {
                const float along = 7.0f * sk.nodes[tip].position.y / height;
                const glm::vec3 bend = 0.35f * swing * glm::vec3(std::cos(along + turn), 0, std::sin(0.8f * along + turn));
                tip = sk.add(sk.nodes[tip].position + glm::normalize(lean + bend + rng.unitVector() * 0.05f) * segment, tip);
            }
            while (!tiers && !nearAttractor(sk.nodes[tip].position) && sk.nodes[tip].position.y < height) {
                const glm::vec3 dir = glm::normalize(lean + rng.unitVector() * 0.05f);
                tip = sk.add(sk.nodes[tip].position + dir * segment, tip);
            }

            // grid over the nodes for the nearest-node queries
            const float cell = influence;
            auto key = [cell](const glm::vec3 p) {
                const glm::ivec3 c = glm::ivec3(glm::floor(p / cell));
                return (static_cast<int64_t>(c.x) * 73856093) ^ (static_cast<int64_t>(c.y) * 19349663) ^
                       (static_cast<int64_t>(c.z) * 83492791);
            };
            std::unordered_map<int64_t, std::vector<int32_t>> grid;
            for (int32_t i = 0; i < static_cast<int32_t>(sk.nodes.size()); ++i) grid[key(sk.nodes[i].position)].push_back(i);

            for (int32_t iteration = 0; iteration < 400 && !attractors.empty(); ++iteration) {
                std::unordered_map<int32_t, glm::vec3> pull;
                std::vector<char> killed(attractors.size(), 0);
                for (size_t a = 0; a < attractors.size(); ++a) {
                    const glm::vec3 p = attractors[a];
                    const glm::ivec3 c = glm::ivec3(glm::floor(p / cell));
                    int32_t best = -1;
                    float bestDist = influence;
                    for (int32_t dz = -1; dz <= 1; ++dz)
                        for (int32_t dy = -1; dy <= 1; ++dy)
                            for (int32_t dx = -1; dx <= 1; ++dx) {
                                const glm::vec3 q = (glm::vec3(c + glm::ivec3(dx, dy, dz)) + 0.5f) * cell;
                                const auto it = grid.find(key(q));
                                if (it == grid.end()) continue;
                                for (const int32_t n: it->second) {
                                    const float d = glm::distance(sk.nodes[n].position, p);
                                    if (d < kill) killed[a] = 1;
                                    if (d < bestDist) {
                                        bestDist = d;
                                        best = n;
                                    }
                                }
                            }
                    if (best >= 0 && !killed[a]) pull[best] += glm::normalize(p - sk.nodes[best].position);
                }
                std::vector<glm::vec3> remaining;
                for (size_t a = 0; a < attractors.size(); ++a)
                    if (!killed[a]) remaining.push_back(attractors[a]);
                attractors.swap(remaining);
                if (pull.empty()) break;
                std::vector<std::pair<int32_t, glm::vec3>> ordered(pull.begin(), pull.end());
                std::ranges::sort(ordered, [](const auto &x, const auto &y) { return x.first < y.first; });
                for (const auto &[n, dirSum]: ordered) {
                    glm::vec3 dir = glm::normalize(dirSum) + s.tropism;
                    if (glm::length(dir) < 1e-4f) continue;
                    dir = glm::normalize(dir + rng.unitVector() * 0.08f);
                    const int32_t child = sk.add(sk.nodes[n].position + dir * segment, n);
                    grid[key(sk.nodes[child].position)].push_back(child);
                }
            }
            return sk;
        }

        // ---------------- conifer (whorls) ----------------

        Skeleton conifer(const TreeSpecies &s, Rng &rng, const float height) {
            Skeleton sk;
            int32_t trunk = sk.add({0, 0, 0}, -1);
            const float crownStart = height * s.crownBase;
            const float crownRadius = height * s.crownRadius;
            const float step = s.segment;
            float nextWhorl = crownStart;
            for (float y = step; y <= height; y += step) {
                trunk = sk.add({rng.uniform(-0.01f, 0.01f), y, rng.uniform(-0.01f, 0.01f)}, trunk);
                if (y < nextWhorl || y > height - 0.4f) continue;
                nextWhorl = y + rng.uniform(0.35f, 0.6f);
                const float rel = (y - crownStart) / (height - crownStart);
                const float length = crownRadius * (1.0f - rel) * rng.uniform(0.85f, 1.1f) + 0.3f;
                const int32_t branches = 5 + static_cast<int32_t>(rng.uniform(0, 3));
                const float phase = rng.uniform(0, 2 * PI);
                for (int32_t b = 0; b < branches; ++b) {
                    const float a = phase + 2 * PI * (static_cast<float>(b) + rng.uniform(-0.2f, 0.2f)) / branches;
                    glm::vec3 dir = glm::normalize(glm::vec3(std::cos(a), rng.uniform(-0.05f, 0.25f), std::sin(a)));
                    int32_t node = trunk;
                    const int32_t segments = std::max(2, static_cast<int32_t>(length / step));
                    for (int32_t k = 0; k < segments; ++k) {
                        dir = glm::normalize(dir + glm::vec3(0, -0.07f, 0)); // droop
                        node = sk.add(sk.nodes[node].position + dir * step, node);
                        // side twigs, alternating
                        if (k % 2 == 1 && k < segments - 1) {
                            const glm::vec3 side = glm::normalize(glm::cross(dir, glm::vec3(0, 1, 0))) *
                                                   (k % 4 == 1 ? 1.0f : -1.0f);
                            int32_t twig = node;
                            const int32_t twigSegments = std::max(1, (segments - k) / 3);
                            for (int32_t t = 0; t < twigSegments; ++t) {
                                twig = sk.add(sk.nodes[twig].position +
                                                      glm::normalize(side + dir * 0.6f + glm::vec3(0, -0.15f, 0)) * step * 0.8f,
                                              twig);
                            }
                        }
                    }
                }
            }
            return sk;
        }

        // ---------------- wood mesh ----------------

        /** Colour of the bark of a trunk or branch of this radius (m). */
        glm::vec3 barkColor(const TreeSpecies &s, const float radius, Rng &rng) {
            if (!s.birchBark) return s.barkColor * rng.uniform(0.85f, 1.1f);

            // a birch turns white with the years, what is thinner than a few centimetres is still brown
            static constexpr glm::vec3 YOUNG = {0.15f, 0.10f, 0.08f};
            return glm::mix(YOUNG, s.barkColor, glm::smoothstep(0.012f, 0.035f, radius)) * rng.uniform(0.92f, 1.06f);
        }

        /** The torn end of a limb that broke off: splinters of pale heartwood around a hollow. ring: the last one of its tube. */
        void addTornEnd(MeshBuilder &mb, const uint32_t ring, const uint32_t sides, const glm::vec3 centre, const glm::vec3 dir, const float radius,
                        const glm::vec3 bark) {
            const glm::vec3 pale = glm::min(bark * 1.7f, glm::vec3(0.62f, 0.56f, 0.46f));
            Rng story(ring);
            const auto first = static_cast<uint32_t>(mb.mesh.vertices.size());
            for (uint32_t j = 0; j < sides; ++j) {
                // longer on one side, where it hung on to the last
                const glm::vec3 out = glm::normalize(mb.mesh.vertices[ring + j].position - centre);
                const float turn = 2.0f * PI * static_cast<float>(j) / static_cast<float>(sides);
                const float torn = radius * (0.9f + 0.7f * std::cos(turn) + story.uniform(-0.45f, 0.45f));
                mb.vertex(centre + out * (0.80f * radius) + dir * torn, out, bark * 0.9f, VegetationMaterial::BARK);
                mb.vertex(centre + out * (0.78f * radius) + dir * torn, dir - 0.5f * out, pale * story.uniform(0.85f, 1.1f), VegetationMaterial::BARK);
            }
            const uint32_t heart = mb.vertex(centre + dir * (0.25f * radius), dir, pale * 0.7f, VegetationMaterial::BARK);
            for (uint32_t j = 0; j < sides; ++j) {
                const uint32_t next = (j + 1) % sides;
                mb.triangle(ring + j, first + 2 * j, first + 2 * next);
                mb.triangle(ring + j, first + 2 * next, ring + next);
                mb.triangle(heart, first + 2 * next + 1, first + 2 * j + 1);
            }
        }

        /** The nodes of the trunk from the root up: always on to the thickest child. */
        std::vector<int32_t> trunkOf(const Skeleton &sk) {
            std::vector<int32_t> trunk = {0};
            while (!sk.nodes[trunk.back()].children.empty()) {
                const std::vector<int32_t> &children = sk.nodes[trunk.back()].children;
                trunk.push_back(*std::ranges::max_element(children, {}, [&sk](const int32_t c) { return sk.nodes[c].radius; }));
            }
            return trunk;
        }

        /**
         * About every second broadleaf tree has lost a limb to a storm, dead ones have lost two: a stump stays, and a gap in the
         * crown. story: draws the lots, the rest of the tree keeps its own.
         */
        void breakLimb(Skeleton &sk, const TreeSpecies &species, Rng story, const float height) {
            if (species.archetype != TreeArchetype::SPACE_COLONIZATION || species.stems != 1 || species.seaFloor) return;
            const uint32_t losses = species.leafless ? 2 : story.uniform() < 0.45f ? 1 : 0;
            for (uint32_t loss = 0; loss < losses; ++loss) {
                // nodes that hang on each one: with a main limb the crown would lose a third of its leaves, and the canopy its cover
                constexpr float MOST = 0.12f;
                std::vector<uint32_t> carried(sk.nodes.size(), 1);
                for (size_t i = sk.nodes.size(); i-- > 0;) if (sk.nodes[i].parent >= 0) carried[sk.nodes[i].parent] += carried[i];
                const float most = species.leafless ? 1.0f : MOST;
                std::vector<int32_t> limbs;
                for (const std::vector<int32_t> trunk = trunkOf(sk); const int32_t n: trunk) {
                    const Node &node = sk.nodes[n];
                    if (node.position.y < 0.25f * height || node.position.y > 0.75f * height) continue;
                    for (const int32_t c: node.children) {
                        const float share = sk.nodes[c].radius / node.radius;
                        if (static_cast<float>(carried[c]) > most * static_cast<float>(sk.nodes.size())) continue;
                        if (share > 0.25f && share < 0.75f && sk.nodes[c].radius > 0.025f && std::ranges::find(trunk, c) == trunk.end()) limbs.push_back(c);
                    }
                }
                if (limbs.empty()) return;
                int32_t end = limbs[std::min(static_cast<size_t>(story.uniform() * static_cast<float>(limbs.size())), limbs.size() - 1)];
                const float keep = story.uniform(0.25f, 0.9f);
                float length = 0;
                while (length < keep && !sk.nodes[end].children.empty()) {
                    const int32_t next = *std::ranges::max_element(sk.nodes[end].children, {}, [&sk](const int32_t c) { return sk.nodes[c].radius; });
                    length += glm::distance(sk.nodes[next].position, sk.nodes[end].position);
                    end = next;
                }

                // parents always stand before their children
                std::vector<int32_t> kept(sk.nodes.size(), -1);
                Skeleton rest;
                for (int32_t i = 0; i < static_cast<int32_t>(sk.nodes.size()); ++i) {
                    const Node &node = sk.nodes[i];
                    const bool gone = node.parent >= 0 && (kept[node.parent] < 0 || node.parent == end);
                    if (gone) continue;
                    kept[i] = rest.add(node.position, node.parent >= 0 ? kept[node.parent] : -1);
                    rest.nodes.back().radius = node.radius;
                    rest.nodes.back().broken = node.broken || i == end;
                }
                sk = std::move(rest);
            }
        }

        /** Where the wood of a tree is (TrunkForm). */
        void describeTrunk(TrunkForm &form, const Skeleton &sk, const TreeSpecies &species) {
            if (species.stems != 1) return;
            const std::vector<int32_t> trunk = trunkOf(sk);
            const float root = sk.nodes[trunk[std::min<size_t>(1, trunk.size() - 1)]].radius;
            form.flare = {root, 40.0f * root, true};
            const glm::vec3 side = anyPerpendicular(glm::normalize(sk.nodes[trunk[std::min<size_t>(1, trunk.size() - 1)]].position - sk.nodes[0].position));
            form.flareTurn = std::atan2(side.z, side.x);
            for (const int32_t n: trunk) {
                const Node &node = sk.nodes[n];
                if (node.radius > 0.35f * root) form.trunk.push_back({node.position, node.radius});
                if (form.clear == 0.0f && node.children.size() > 1 && node.position.y > 0.5f) form.clear = node.position.y;
            }

            // evenly over the crown
            std::vector<TrunkForm::Point> limbs;
            for (const Node &node: sk.nodes) {
                const float away = glm::length(glm::vec2(node.position.x, node.position.z));
                if (node.radius > 0.05f && node.radius < 0.25f && away > 1.0f && node.position.y > 3.5f) limbs.push_back({node.position, node.radius});
            }
            constexpr size_t MOST = 12;
            const size_t count = std::min(limbs.size(), MOST);
            for (size_t k = 0; k < count; ++k) form.limbs.push_back(limbs[k * limbs.size() / count]);
            form.seats = nestSeats(species, sk);
        }

        /** Tubes along chains: each node continues with its thickest child; other children start new chains. */
        void buildWood(MeshBuilder &mb, const Skeleton &sk, const TreeSpecies &s, Rng &rng, const uint32_t lod = 0) {
            static constexpr float MIN_START_RADIUS[TREE_LODS] = {0.0f, 0.018f, 0.036f, 0.06f, 0.12f};
            static constexpr size_t STRIDES[TREE_LODS] = {1, 2, 3, 4, 8};

            // heights in RootFlare::reach
            static constexpr std::array FOOT_RINGS = {0.0f, 0.12f, 0.28f, 0.48f, 0.75f, 1.1f, 1.6f, 2.4f};
            const float minStartRadius = MIN_START_RADIUS[lod];
            const size_t stride = STRIDES[lod];
            std::vector<int32_t> starts = {0};
            for (size_t si = 0; si < starts.size(); ++si) {
                std::vector<int32_t> chain;
                int32_t n = starts[si];
                if (sk.nodes[n].parent >= 0) chain.push_back(sk.nodes[n].parent); // start inside the parent
                while (true) {
                    chain.push_back(n);
                    const Node &node = sk.nodes[n];
                    if (node.children.empty()) break;
                    int32_t thickest = node.children[0];
                    for (const int32_t c: node.children)
                        if (sk.nodes[c].radius > sk.nodes[thickest].radius) thickest = c;
                    for (const int32_t c: node.children)
                        if (c != thickest) starts.push_back(c);
                    n = thickest;
                }
                if (chain.size() < 2) continue;
                const float startRadius = sk.nodes[chain[1]].radius;
                if (si > 0 && startRadius < minStartRadius) continue; // the trunk chain always stays

                // only trees stand on roots (stems == 1), the crown of a palm hangs on a plain pole
                const bool flared = si == 0 && s.stems == 1 && s.archetype != TreeArchetype::PALM && lod < 4;
                const RootFlare flare = {startRadius, 40.0f * startRadius, lod < 2};
                const int32_t sides = flared && lod < 2 ? (lod == 0 ? 20 : 10)
                                : lod == 0 ? std::clamp(3 + static_cast<int32_t>(startRadius * 60.0f), 3, 12)
                                : lod == 1 ? std::clamp(3 + static_cast<int32_t>(startRadius * 25.0f), 3, 6)
                                           : (lod <= 3 && startRadius > 0.15f ? 5 : 3);
                glm::vec3 dir = glm::normalize(sk.nodes[chain[1]].position - sk.nodes[chain[0]].position);
                glm::vec3 side = anyPerpendicular(dir);
                int32_t previousRing = -1;
                const auto addRing = [&](const glm::vec3 position, const float radius, const glm::vec3 color) {
                    const glm::vec3 up = glm::cross(dir, side);
                    const int32_t ring = static_cast<int32_t>(mb.mesh.vertices.size());
                    for (int32_t j = 0; j < sides; ++j) {
                        const float a = 2 * PI * static_cast<float>(j) / static_cast<float>(sides);
                        const glm::vec3 n = side * std::cos(a) + up * std::sin(a);
                        const bool foot = flared && position.y < 4.0f * flare.reach();
                        const float wide = foot ? flare.factor(position.y, a) : 1.0f;
                        const glm::vec3 around = up * std::cos(a) - side * std::sin(a);
                        mb.vertex(position + n * (radius * wide), foot ? flare.normal(position.y, a, radius, n, around, dir) : n,
                                  color, VegetationMaterial::BARK);
                    }
                    for (int32_t j = 0; previousRing >= 0 && j < sides; ++j) {
                        const uint32_t a0 = previousRing + j, a1 = previousRing + (j + 1) % sides;
                        const uint32_t b0 = ring + j, b1 = ring + (j + 1) % sides;
                        mb.triangle(a0, b0, b1);
                        mb.triangle(a0, b1, a1);
                    }
                    previousRing = ring;
                };
                glm::vec3 last = sk.nodes[chain[0]].position;
                float lastRadius = startRadius;
                size_t step = 0;
                for (size_t k = 0; k < chain.size(); ++k) {
                    if (k != 0 && k + 1 != chain.size() && k % stride != 0) continue;
                    const Node &node = sk.nodes[chain[k]];
                    const glm::vec3 next = k + 1 < chain.size() ? sk.nodes[chain[k + 1]].position : node.position + dir;
                    const glm::vec3 newDir = glm::normalize(next - (k > 0 ? sk.nodes[chain[k - 1]].position : node.position));
                    // parallel transport of the side vector
                    side = glm::normalize(side - newDir * glm::dot(side, newDir));
                    dir = newDir;

                    // the first ring sits inside the parent, with the child's radius
                    const float radius = k == 0 ? sk.nodes[chain[1]].radius : node.radius;
                    const glm::vec3 color = barkColor(s, radius, rng);

                    // the curve of the foot needs more rings than the nodes give
                    for (; flared && lod < 3 && step < FOOT_RINGS.size() && FOOT_RINGS[step] * flare.reach() < node.position.y; step += lod == 0 ? 1 : 2) {
                        const float y = FOOT_RINGS[step] * flare.reach();
                        const float t = (y - last.y) / std::max(node.position.y - last.y, 1e-4f);
                        if (t > 0.0f) addRing(glm::mix(last, node.position, t), glm::mix(lastRadius, radius, t), color);
                    }
                    addRing(node.position, radius, color);
                    last = node.position;
                    lastRadius = radius;
                }
                if (sk.nodes[chain.back()].broken && lod < 2) addTornEnd(mb, static_cast<uint32_t>(previousRing), static_cast<uint32_t>(sides), last, dir, lastRadius, s.barkColor);
            }
        }

        // ---------------- leaves ----------------

        void addLeaf(MeshBuilder &mb, const glm::vec3 base, const glm::vec3 dir, const glm::vec3 normal, const float size,
                     const glm::vec3 color, const float width = 0.45f) {
            // diamond with a bent midrib: 5 vertices, 4 triangles... kept at 4 vertices / 2 triangles for the budget
            const glm::vec3 across = glm::normalize(glm::cross(dir, normal)) * size * width;
            const uint32_t a = mb.vertex(base, normal, color, VegetationMaterial::LEAF);
            const uint32_t b = mb.vertex(base + dir * size + across, normal, color, VegetationMaterial::LEAF);
            const uint32_t c = mb.vertex(base + dir * size * 2.0f, normal, color * 1.08f, VegetationMaterial::LEAF);
            const uint32_t d = mb.vertex(base + dir * size - across, normal, color, VegetationMaterial::LEAF);
            mb.triangle(a, b, c);
            mb.triangle(a, c, d);
        }

        /**
         * Alpha-tested leaf card (cluster texture, variant 0 broad / 1 small / 2 needles): base on the twig, extending
         * `length` along dir, `width` across. Vertices carry the crown-bent `shading` normal; the texture's normal map
         * adds the leaf relief in the fragment shader.
         */
        void addLeafCard(MeshBuilder &mb, const glm::vec3 base, const glm::vec3 dir, const glm::vec3 normal,
                         const glm::vec3 shading, const float length, const float width, const glm::vec3 color,
                         const uint32_t variant, const bool mirrored = false) {
            const glm::vec3 across = glm::normalize(glm::cross(dir, normal)) * width * (mirrored ? -0.5f : 0.5f);
            const glm::vec3 tip = base + dir * length;
            const uint32_t a = mb.leafVertex(base - across, shading, color * 0.9f, 0, variant);
            const uint32_t b = mb.leafVertex(base + across, shading, color * 0.9f, 1, variant);
            const uint32_t c = mb.leafVertex(tip + across, shading, color * 1.08f, 2, variant);
            const uint32_t d = mb.leafVertex(tip - across, shading, color * 1.08f, 3, variant);
            mb.triangle(a, b, c);
            mb.triangle(a, c, d);
        }

        /** Ellipsoid around the leaf carriers of a tree: tells how much light reaches a leaf. */
        struct Crown {
            glm::vec3 centre = {0, 0, 0};
            glm::vec3 extent = {1, 1, 1};

            Crown(const Skeleton &sk, const std::vector<int32_t> &carriers) {
                if (carriers.empty()) return;
                glm::vec3 low(1e9f), high(-1e9f);
                for (const int32_t i: carriers) {
                    low = glm::min(low, sk.nodes[i].position);
                    high = glm::max(high, sk.nodes[i].position);
                }
                centre = (low + high) * 0.5f;
                extent = glm::max((high - low) * 0.5f, glm::vec3(0.1f));
            }

            /** Share of the light that the leaves around p let through: 1 on the outside, less inside and on the underside. */
            [[nodiscard]] float light(const glm::vec3 &p) const {
                const glm::vec3 q = (p - centre) / extent;
                const float outside = glm::smoothstep(0.25f, 1.0f, glm::length(q));
                const float above = glm::smoothstep(-1.0f, 0.6f, q.y);
                return (0.35f + 0.65f * outside) * (0.6f + 0.4f * above);
            }
        };

        /** Colour of the leaves at the end of a branch: here and there they have just come out, light and a little bronze. */
        glm::vec3 newShoot(const glm::vec3 tint, const TreeSpecies &s, const int32_t carrier) {
            const uint32_t lot = seedOf(78, static_cast<uint32_t>(carrier), 0);
            if (s.needleLeaves || s.archetype == TreeArchetype::CONIFER || s.leafColor.r >= 0.75f * s.leafColor.g || (lot & 1023u) > 122u) return tint;
            const float share = 0.5f + 0.5f * static_cast<float>(lot >> 10 & 255u) / 255.0f;
            glm::vec3 fresh = glm::mix(tint, tint * glm::vec3(1.9f, 1.25f, 1.0f), share);

            // as red as green would be snow or blossom (leafBlue)
            fresh.r = std::min(fresh.r, 0.80f * fresh.g);
            return fresh;
        }

        /** Packed colour of a petal as leafBlue (vegetation_common.glsl) expects it: 1.25 - 1.44 times as much red as green, also where it is dark. */
        uint32_t keepPink(const uint32_t packed) {
            const uint32_t green = std::clamp(packed >> 21 & 31u, 3u, 24u), red = std::clamp(packed >> 16 & 31u, (5 * green + 3) / 4, 36 * green / 25);
            return (packed & ~(1023u << 16)) | red << 16 | green << 21;
        }

        void buildLeaves(MeshBuilder &mb, const Skeleton &sk, const TreeSpecies &s, Rng &rng, bool needles,
                         const uint32_t lod = 0) {
            if (s.leafless) return;
            needles = needles || s.needleLeaves;
            const bool cards = lod < OPAQUE_LOD; // alpha-tested cluster cards, then opaque diamonds
            const uint32_t cardVariant = needles ? 2u : (s.leafSize < 0.3f ? 1u : 0u);
            const int32_t perLeaf = 2;
            static constexpr float LOD_SCALES[TREE_LODS] = {1.0f, 1.0f / 7.0f, 1.0f / 14.0f, 1.0f / 45.0f, 1.0f / 130.0f};
            const float lodScale = LOD_SCALES[lod];
            std::vector<int32_t> carriers;
            for (int32_t i = 0; i < static_cast<int32_t>(sk.nodes.size()); ++i) {
                const Node &n = sk.nodes[i];
                if (n.parent >= 0 && !n.broken && (n.children.empty() || n.radius < s.leafRadiusLimit)) carriers.push_back(i);
            }
            const int32_t woodTriangles = static_cast<int32_t>(mb.mesh.indices.size() / 3);
            const int32_t leafBudget =
                    std::max(lod == 0 ? 0 : 24, static_cast<int32_t>(static_cast<float>(s.targetTriangles) * lodScale) - woodTriangles) /
                    perLeaf;
            const float wanted = static_cast<float>(carriers.size()) * static_cast<float>(s.leavesPerTip);
            const float keep = std::min(1.0f, static_cast<float>(leafBudget) / std::max(1.0f, wanted));
            // coarser LODs: fewer leaves, each larger so the crown keeps its coverage (area ~ count * size^2)
            const float keep0 = std::min(1.0f, static_cast<float>(s.targetTriangles) * 0.7f / (needles ? 2.0f : 4.0f) /
                                                       std::max(1.0f, wanted));
            const float sizeScale = lod == 0 ? 1.0f : std::clamp(std::sqrt(keep0 / std::max(keep, 1e-4f)) * (needles ? 1.0f : 1.15f),
                                                                  1.0f, 7.0f);
            const glm::vec3 centre = {0, mb.mesh.height * 0.6f, 0};
            const Crown crown(sk, carriers);
            const size_t firstLeaf = mb.mesh.vertices.size();
            for (const int32_t i : carriers) {
                const Node &n = sk.nodes[i];
                const glm::vec3 branchDir = glm::normalize(n.position - sk.nodes[n.parent].position);
                glm::vec3 tint = s.leafColor * crown.light(n.position) * rng.uniform(0.85f, 1.25f) * glm::vec3(rng.uniform(0.95f, 1.08f), 1, 1);
                if (n.children.empty()) tint = newShoot(tint, s, i);
                for (uint32_t l = 0; l < s.leavesPerTip; ++l) {
                    if (rng.uniform() > keep) continue;
                    if (needles) {
                        // needle spray: a flat fan along the twig, facing up-ish
                        const glm::vec3 d = glm::normalize(branchDir + rng.unitVector() * 0.35f);
                        const glm::vec3 nrm = glm::normalize(glm::vec3(0, 1, 0) + rng.unitVector() * 0.3f);
                        const glm::vec3 at = n.position - branchDir * s.segment * rng.uniform(0, 1);
                        if (cards) {
                            const float size = s.leafSize * sizeScale;
                            addLeafCard(mb, at - d * size * 0.2f, d, nrm, nrm, size * 2.2f, size * 1.3f, tint, cardVariant);
                        } else {
                            addLeaf(mb, at, d, nrm, s.leafSize * sizeScale, tint, 0.5f);
                        }
                    } else {
                        // broad leaves: outward from the crown centre, random tilt
                        const glm::vec3 out = glm::normalize(n.position - centre + glm::vec3(0, 0.3f, 0));
                        const glm::vec3 d = glm::normalize(out * 0.6f + rng.unitVector() * 0.8f);
                        glm::vec3 nrm = glm::normalize(glm::vec3(0, 1, 0) + out * 0.6f + rng.unitVector() * 0.5f);
                        nrm = glm::normalize(nrm - d * glm::dot(nrm, d));
                        // shading normal: mostly the crown's outward direction (canopy reads as a volume)
                        const glm::vec3 crownOut = glm::normalize(n.position - centre);
                        const glm::vec3 shading = glm::normalize(glm::mix(nrm, crownOut, 0.7f));
                        // one leaf stands for a cluster (opaque, no alpha test): wide, spread around the twig
                        const float size = s.leafSize * sizeScale * rng.uniform(0.75f, 1.25f);
                        const glm::vec3 at = n.position + rng.unitVector() * size * 1.2f - d * size * 0.6f;
                        if (cards) {
                            addLeafCard(mb, at - d * size * 0.3f, d, nrm, shading, size * 2.1f, size * 1.6f, tint, cardVariant,
                                        (seedOf(77, static_cast<uint32_t>(i), l) & 1u) != 0);
                        } else {
                            addLeaf(mb, at, d, shading, size, tint, 0.7f);
                        }
                    }
                }
            }
            for (size_t k = firstLeaf; s.leafColor.b > s.leafColor.g && k < mb.mesh.vertices.size(); ++k) mb.mesh.vertices[k].packed = keepPink(mb.mesh.vertices[k].packed);
        }

        // ---------------- palm ----------------

        void buildPalm(MeshBuilder &mb, const TreeSpecies &s, Rng &rng, const float height, const uint32_t lod) {
            // trunk: curved, ring bulges
            Skeleton sk;
            int32_t node = sk.add({0, 0, 0}, -1);
            const glm::vec3 lean = glm::normalize(glm::vec3(rng.uniform(-1, 1), 0, rng.uniform(-1, 1))) * rng.uniform(0.15f, 0.35f);
            const uint32_t segments = static_cast<uint32_t>(height / 0.35f);
            for (uint32_t i = 1; i <= segments; ++i) {
                const float t = static_cast<float>(i) / segments;
                node = sk.add(glm::vec3(lean.x, 0, lean.z) * height * t * t + glm::vec3(0, height * t, 0), node);
            }
            for (size_t i = 0; i < sk.nodes.size(); ++i) {
                const float t = static_cast<float>(i) / segments;
                sk.nodes[i].radius = s.trunkRadius * (1.0f - 0.33f * t) * (1.0f + 0.08f * std::sin(static_cast<float>(i) * 2.2f));
            }
            buildWood(mb, sk, s, rng, lod);
            const glm::vec3 top = sk.nodes.back().position;
            // fronds
            const uint32_t fronds = s.fronds > 0 ? s.fronds + static_cast<uint32_t>(rng.uniform(0, 4))
                                            : 18 + static_cast<uint32_t>(rng.uniform(0, 6));
            for (uint32_t f = 0; f < fronds; ++f) {
                const float a = 2 * PI * (static_cast<float>(f) + rng.uniform(-0.3f, 0.3f)) / fronds;
                const float rise = rng.uniform(0.1f, 0.9f);
                const glm::vec3 out = glm::vec3(std::cos(a), 0, std::sin(a));
                const float length = s.frondLength > 0 ? s.frondLength * rng.uniform(0.8f, 1.15f) : rng.uniform(3.5f, 5.0f);
                const glm::vec3 tint0 = s.leafColor * rng.uniform(0.85f, 1.1f);
                if (s.stiffFronds) {
                    // yucca: straight sword leaves in a spherical rosette (upper ones point up, lower ones droop)
                    const float elevation = rng.uniform(-0.6f, 1.3f);
                    const glm::vec3 d = glm::normalize(out + glm::vec3(0, elevation, 0));
                    const glm::vec3 nrm = glm::normalize(glm::cross(glm::cross(d, glm::vec3(0, 1, 0)), d) + glm::vec3(0, 0.01f, 0));
                    addLeaf(mb, top, d, glm::dot(nrm, glm::vec3(0, 1, 0)) < 0 ? -nrm : nrm, length * 0.5f, tint0, 0.07f);
                    continue;
                }
                glm::vec3 p = top;
                glm::vec3 dir = glm::normalize(out + glm::vec3(0, rise, 0));
                const uint32_t pieces = lod == 0 ? 34 : (lod == 1 ? 12 : (lod == 2 ? 8 : 5));
                const float leafletWidth = 0.14f * std::sqrt(34.0f / static_cast<float>(pieces));
                const float arc = 0.11f * 34.0f / static_cast<float>(pieces);
                const glm::vec3 tint = tint0;
                for (uint32_t k = 0; k < pieces; ++k) {
                    dir = glm::normalize(dir + glm::vec3(0, -arc, 0)); // the frond arcs over
                    const glm::vec3 next = p + dir * (length / pieces);
                    const float t = static_cast<float>(k) / pieces;
                    const float leaflet = 0.75f * std::sin(PI * std::min(1.0f, t * 1.15f + 0.05f));
                    const glm::vec3 across = glm::normalize(glm::cross(dir, glm::vec3(0, 1, 0)));
                    const glm::vec3 nrm = glm::normalize(glm::cross(across, dir));
                    for (const float sign: {1.0f, -1.0f}) {
                        for (uint32_t pair = 0; pair < 2; ++pair) { // two leaflets per side and piece
                            const glm::vec3 lDir = glm::normalize(across * sign + dir * (0.35f + 0.25f * static_cast<float>(pair)) +
                                                                  glm::vec3(0, -0.3f - 0.1f * pair, 0));
                            addLeaf(mb, p + dir * (length / pieces) * 0.5f * static_cast<float>(pair), lDir, nrm,
                                    (leaflet * 0.5f + 0.05f) * length / 4.25f, tint * (pair ? 0.92f : 1.0f), leafletWidth);
                        }
                    }
                    p = next;
                }
            }
        }

        // ---------------- bamboo ----------------

        /**
         * A clump of culms: hollow green stems with rings at the nodes, bending outward at the top under their leaves; thin side
         * branches with narrow leaves in the upper two thirds. Every LOD draws the same numbers, lower ones skip rings and leaves.
         */
        void buildBamboo(MeshBuilder &mb, const TreeSpecies &s, Rng &rng, const float height, const uint32_t lod) {
            constexpr uint32_t CULMS = 7;
            constexpr uint32_t NODES = 26;
            constexpr uint32_t LEAVES = 11;
            static constexpr std::array<int32_t, TREE_LODS> SIDES = {7, 4, 3, 3, 3};

            // nodes per ring of the stem, and leaves of which one is kept (wider, for the same cover)
            static constexpr std::array<uint32_t, TREE_LODS> RING_STEP = {1, 5, 8, 13, 26};
            static constexpr std::array<uint32_t, TREE_LODS> LEAF_STEP = {1, 4, 8, 14, 40};
            const int32_t sides = SIDES[lod];

            // far away single leaves blur into a cover: a bit more of it closes the gaps
            const float leafScale = std::sqrt(static_cast<float>(LEAF_STEP[lod])) * (lod < OPAQUE_LOD ? 1.0f : 1.4f);
            uint32_t leaf = 0;
            for (uint32_t culm = 0; culm < CULMS; ++culm) {
                const float angle = 2 * PI * (static_cast<float>(culm) + rng.uniform(-0.35f, 0.35f)) / CULMS;
                const glm::vec3 out = {std::cos(angle), 0, std::sin(angle)};
                const glm::vec3 root = out * rng.uniform(0.25f, 1.5f);
                const float length = height * rng.uniform(0.7f, 1.0f);
                const float reach = length * rng.uniform(0.10f, 0.24f);
                const float radius = 0.0042f * length * rng.uniform(0.85f, 1.15f);
                const glm::vec3 stemColor = glm::mix(s.barkColor, glm::vec3(0.50f, 0.47f, 0.18f), rng.uniform(0.0f, 0.7f));
                const auto place = [&](const float t) {
                    return root + glm::vec3(0, -0.2f + (length + 0.2f) * t - 0.35f * reach * std::pow(t, 5.0f), 0) + out * reach * t * t * t;
                };
                int32_t previous = -1;
                const auto ring = [&](const float t, const float r, const glm::vec3 color) {
                    const glm::vec3 centre = place(t);
                    const int32_t first = static_cast<int32_t>(mb.mesh.vertices.size());
                    for (int32_t j = 0; j < sides; ++j) {
                        const float a = 2 * PI * static_cast<float>(j) / static_cast<float>(sides);
                        const glm::vec3 n = {std::cos(a), 0, std::sin(a)};
                        mb.vertex(centre + n * r, n, color, VegetationMaterial::FLESH);
                    }
                    for (int32_t j = 0; previous >= 0 && j < sides; ++j) {
                        const uint32_t a0 = previous + j, a1 = previous + (j + 1) % sides;
                        const uint32_t b0 = first + j, b1 = first + (j + 1) % sides;
                        mb.triangle(a0, b0, b1);
                        mb.triangle(a0, b1, a1);
                    }
                    previous = first;
                };
                for (uint32_t node = 0; node <= NODES; node += RING_STEP[lod]) {
                    const float t = static_cast<float>(node) / NODES;
                    const float r = radius * (1.0f - 0.75f * t);
                    ring(t, r, stemColor);
                    if (lod == 0 && node < NODES) {
                        // the node: a ridge with a pale band of wax above it
                        ring(t + 0.0016f, r * 1.22f, stemColor * 0.55f);
                        ring(t + 0.0034f, r, glm::mix(stemColor, glm::vec3(0.62f, 0.62f, 0.50f), 0.7f));
                        ring(t + 0.0075f, r, stemColor);
                    }
                }
                for (uint32_t node = 8; node <= NODES; ++node) {
                    const float t = static_cast<float>(node) / NODES;
                    const float a = angle + static_cast<float>(node) * 2.4f + rng.uniform(-0.5f, 0.5f);
                    const glm::vec3 side = glm::normalize(glm::vec3(std::cos(a), rng.uniform(0.15f, 0.7f), std::sin(a)));
                    const float branch = length * 0.13f * std::sin(PI * std::min(1.0f, 1.15f * t - 0.12f)) + 0.25f;
                    const glm::vec3 base = place(t);
                    if (lod == 0) addLeaf(mb, base, side, anyPerpendicular(side), branch * 0.42f, stemColor * 0.7f, 0.012f);
                    for (uint32_t k = 0; k < LEAVES; ++k, ++leaf) {
                        const float along = (static_cast<float>(k) + 1.0f) / LEAVES;
                        const glm::vec3 at = base + side * branch * along - glm::vec3(0, 0.25f * branch * along * along, 0);
                        const glm::vec3 dir = glm::normalize(side * 0.7f + rng.unitVector() * 0.8f + glm::vec3(0, -0.35f, 0));
                        const float size = s.leafSize * rng.uniform(0.75f, 1.25f);

                        // outer leaves are lit, those between the culms are not
                        const glm::vec3 color = s.leafColor * rng.uniform(0.8f, 1.2f) * (0.62f + 0.38f * along);
                        if (leaf % LEAF_STEP[lod] != 0) continue;
                        const glm::vec3 across = glm::normalize(glm::cross(dir, side + glm::vec3(0.01f, 0.02f, 0)));
                        const glm::vec3 face = glm::normalize(glm::cross(across, dir));
                        const glm::vec3 normal = glm::normalize((face.y < 0 ? -face : face) + 0.6f * side + glm::vec3(0, 0.4f, 0));
                        addLeaf(mb, at, dir, normal, size * leafScale, color, lod < OPAQUE_LOD ? 0.19f : 0.28f);
                    }
                }
            }
        }

        // ---------------- giant mushroom ----------------

        /**
         * Parametric grid (u periodic around the axis, v open), normals from central differences of the positions,
         * flipped to agree with orient(p). Returns the first vertex index.
         */
        template<typename Position, typename Colour, typename Material, typename Orient>
        uint32_t lathe(MeshBuilder &mb, const int32_t radial, const int32_t rings, Position position, Colour colour,
                       Material material, Orient orient) {
            std::vector<glm::vec3> grid(static_cast<size_t>(radial) * (rings + 1));
            for (int32_t r = 0; r <= rings; ++r)
                for (int32_t j = 0; j < radial; ++j)
                    grid[r * radial + j] = position(static_cast<float>(j) / radial, static_cast<float>(r) / rings);
            const auto first = static_cast<uint32_t>(mb.mesh.vertices.size());
            for (int32_t r = 0; r <= rings; ++r) {
                for (int32_t j = 0; j < radial; ++j) {
                    const glm::vec3 p = grid[r * radial + j];
                    const glm::vec3 du = grid[r * radial + (j + 1) % radial] - grid[r * radial + (j + radial - 1) % radial];
                    const glm::vec3 dv = grid[std::min(r + 1, rings) * radial + j] - grid[std::max(r - 1, 0) * radial + j];
                    glm::vec3 n = glm::cross(dv, du);
                    if (glm::dot(n, n) < 1e-12f) n = orient(p);
                    n = glm::normalize(n);
                    if (glm::dot(n, orient(p)) < 0) n = -n;
                    const float u = static_cast<float>(j) / radial, v = static_cast<float>(r) / rings;
                    mb.vertex(p, n, colour(u, v, p), material(u, v, p));
                }
            }
            for (int32_t r = 0; r < rings; ++r)
                for (int32_t j = 0; j < radial; ++j) {
                    const uint32_t a0 = first + r * radial + j, a1 = first + r * radial + (j + 1) % radial;
                    const uint32_t b0 = a0 + radial, b1 = a1 + radial;
                    mb.triangle(a0, b0, b1);
                    mb.triangle(a0, b1, a1);
                }
            return first;
        }

        /**
         * Giant cave mushroom (~24k triangles): fibrous twisted stem with a bulbous foot in a torn volva cup, a
         * drooping ring (annulus), a convex cap with an umbo, wavy in-rolled rim and raised glowing warts, the cap
         * underside and ~190 gill plates (full / 3/4 / 1/2 length, deepest mid-way).
         */
        void buildMushroom(MeshBuilder &mb, const TreeSpecies &s, Rng &rng, const float height) {
            const glm::vec3 bend = glm::vec3(rng.uniform(-1, 1), 0, rng.uniform(-1, 1)) * 0.10f * height;
            const float stemRadius = height * rng.uniform(0.065f, 0.085f);
            const float capRadius = height * rng.uniform(0.48f, 0.6f);
            const float capHeight = capRadius * rng.uniform(0.38f, 0.5f);
            const float twist = rng.uniform(0.4f, 0.9f);
            const float phase[6] = {rng.uniform(0, 2 * PI), rng.uniform(0, 2 * PI), rng.uniform(0, 2 * PI),
                                    rng.uniform(0, 2 * PI), rng.uniform(0, 2 * PI), rng.uniform(0, 2 * PI)};
            const auto axis = [&](const float t) { return bend * std::sin(t * PI) + glm::vec3(0, height * t, 0); };
            const glm::vec3 top = axis(1.0f);
            const float undersideY = top.y - capHeight * 0.12f; // where the stem meets the cap
            const float stemTop = 1.0f - (top.y - undersideY) / height;

            // ---- stem: fibrous ridges along a slow twist, bulbous foot, slightly embedded in the ground
            const auto stemRadiusAt = [&](const float t, const float a) {
                const float base = stemRadius * (1.0f - 0.22f * t + 0.75f * std::exp(-t * 9.0f));
                const float ridge = 0.035f * std::sin(13.0f * (a + t * twist) + phase[0]) +
                                    0.02f * std::sin(29.0f * (a + t * twist * 0.7f) + phase[1]);
                return base * (1.0f + ridge);
            };
            const auto stemPos = [&](const float u, const float v) {
                const float t = v * stemTop - 0.03f * (1.0f - v);
                const float a = 2 * PI * u;
                return axis(std::max(t, 0.0f)) + glm::vec3(std::cos(a), 0, std::sin(a)) * stemRadiusAt(t, a) +
                       glm::vec3(0, std::min(t, 0.0f) * height, 0);
            };
            const glm::vec3 stemColour = s.barkColor;
            lathe(mb, 48, 40, stemPos,
                  [&](float u, float v, glm::vec3) {
                      const float streak = 0.5f + 0.5f * std::sin(41.0f * u * 2 * PI + phase[2] + v * 3.0f);
                      const float dirt = std::exp(-v * 6.0f); // foot: soil-stained
                      return glm::mix(stemColour * (0.88f + 0.12f * streak), glm::vec3(0.36f, 0.30f, 0.24f), dirt * 0.7f);
                  },
                  [](float, float, glm::vec3) { return VegetationMaterial::FLESH; },
                  [&](const glm::vec3 p) {
                      const glm::vec3 c = axis(std::clamp(p.y / height, 0.0f, 1.0f));
                      return glm::normalize(glm::vec3(p.x - c.x, 0.001f, p.z - c.z));
                  });

            // ---- volva: torn cup around the foot (two-sided)
            const float footRadius = stemRadiusAt(0.0f, 0.0f);
            lathe(mb, 48, 5,
                  [&](const float u, const float v) {
                      const float a = 2 * PI * u;
                      const float lobes = 0.55f + 0.45f * std::abs(std::sin(a * 2.5f + phase[3]));
                      const float h = height * 0.07f * lobes * v;
                      const float r = footRadius * (1.08f + 0.25f * std::sin(v * PI * 0.8f)) + 0.02f * height * v * v;
                      return glm::vec3(std::cos(a) * r, h - 0.05f, std::sin(a) * r);
                  },
                  [&](float, float v, glm::vec3) { return glm::mix(glm::vec3(0.34f, 0.29f, 0.23f), stemColour * 0.8f, v); },
                  [](float, float, glm::vec3) { return VegetationMaterial::LEAF; },
                  [](const glm::vec3 p) { return glm::normalize(glm::vec3(p.x, 0.0f, p.z)); });

            // ---- annulus: a skirt drooping from the upper stem, ragged lower edge (two-sided)
            const float ringT = stemTop * rng.uniform(0.68f, 0.78f);
            lathe(mb, 48, 4,
                  [&](const float u, const float v) {
                      const float a = 2 * PI * u;
                      const float r0 = stemRadiusAt(ringT, a) * 0.98f;
                      const float rag = 1.0f + 0.18f * std::sin(a * 9.0f + phase[4]) * std::sin(a * 4.0f) * v;
                      const float r = r0 + stemRadius * 0.55f * std::sin(v * PI * 0.5f) * rag;
                      const float y = -stemRadius * 0.9f * v * v * rag;
                      return axis(ringT) + glm::vec3(std::cos(a) * r, y, std::sin(a) * r);
                  },
                  [&](float, float v, glm::vec3) { return stemColour * (0.95f - 0.15f * v); },
                  [](float, float, glm::vec3) { return VegetationMaterial::LEAF; },
                  [&](const glm::vec3 p) {
                      const glm::vec3 c = axis(ringT);
                      return glm::normalize(glm::vec3(p.x - c.x, 0.3f, p.z - c.z));
                  });

            // ---- cap top: convex, umbo, wavy in-rolled rim, raised glowing warts
            const auto rimWave = [&](const float a) {
                return 1.0f + 0.045f * std::sin(3 * a + phase[0]) + 0.025f * std::sin(7 * a + phase[1]) +
                       0.012f * std::sin(17 * a + phase[2]);
            };
            const auto capBase = [&](const float u, const float v) {
                const float a = 2 * PI * u;
                const float r = capRadius * rimWave(a) * std::pow(std::sin(v * PI * 0.5f), 0.85f);
                const float droop = v > 0.78f ? (v - 0.78f) / 0.22f : 0.0f;
                const float y = capHeight * std::cos(v * PI * 0.5f) + capHeight * 0.10f * std::exp(-v * v / 0.02f) -
                                capHeight * 0.35f * droop * droop - capHeight * 0.12f;
                const float inroll = 1.0f - 0.04f * droop * droop;
                return top + glm::vec3(std::cos(a) * r * inroll, y, std::sin(a) * r * inroll);
            };
            struct Wart {
                glm::vec3 centre;
                float radius;
            };
            std::vector<Wart> warts;
            for (uint32_t i = 0; i < 42; ++i) {
                const float v = std::sqrt(rng.uniform(0.01f, 0.85f));
                warts.push_back({capBase(rng.uniform(0, 1), v), capRadius * rng.uniform(0.045f, 0.09f)});
            }
            const auto wartWeight = [&](const glm::vec3 p) {
                float w = 0;
                for (const Wart &wart: warts) {
                    const float d = glm::length(p - wart.centre) / wart.radius;
                    w = std::max(w, std::max(0.0f, 1.0f - d * d));
                }
                return w;
            };
            const glm::vec3 capCentreBelow = top - glm::vec3(0, capHeight * 1.5f, 0);
            const glm::vec3 capDark = s.leafColor * 0.6f, capLight = glm::mix(s.leafColor, glm::vec3(0.75f, 0.6f, 0.6f), 0.3f);
            lathe(mb, 160, 40,
                  [&](const float u, const float v) {
                      const glm::vec3 p = capBase(u, v);
                      const glm::vec3 out = glm::normalize(p - capCentreBelow);
                      return p + out * (capRadius * 0.018f * wartWeight(p));
                  },
                  [&](const float u, const float v, const glm::vec3 p) {
                      const float w = wartWeight(p);
                      if (w > 0.5f) return glm::vec3(0.55f, 0.95f, 0.9f); // cyan: vegetation.frag glow key
                      const float mottle = 0.5f + 0.25f * std::sin(23 * u * 2 * PI + v * 9 + phase[3]) *
                                                          std::sin(11 * u * 2 * PI - v * 13 + phase[4]);
                      const glm::vec3 base = glm::mix(capDark, capLight, std::pow(v, 1.3f)) * (0.85f + 0.3f * mottle);
                      return glm::mix(base, glm::vec3(0.75f, 0.72f, 0.66f), w * 1.6f); // pale halo around warts
                  },
                  // glow is decided per pixel from the interpolated colour (round spots, not per-triangle steps)
                  [](float, float, glm::vec3) { return VegetationMaterial::FLESH; },
                  [&](const glm::vec3 p) { return glm::normalize(p - capCentreBelow); });

            // ---- underside surface: rim -> stem, rising toward the stem
            const glm::vec3 gillColour = {0.62f, 0.54f, 0.45f};
            const auto underPos = [&](const float u, const float w) { // w 0 rim .. 1 stem
                const float a = 2 * PI * u;
                const glm::vec3 rim = capBase(u, 1.0f);
                const float r = glm::mix(glm::length(glm::vec2(rim.x - top.x, rim.z - top.z)) * 0.995f,
                                         stemRadiusAt(stemTop, a), w);
                const float y = glm::mix(rim.y, undersideY, std::pow(w, 0.55f));
                return glm::vec3(top.x + std::cos(a) * r, y, top.z + std::sin(a) * r);
            };
            lathe(mb, 160, 8, underPos,
                  [&](float, float w, glm::vec3) { return gillColour * (0.55f + 0.2f * w); },
                  [](float, float, glm::vec3) { return VegetationMaterial::FLESH; },
                  [](glm::vec3) { return glm::vec3(0, -1, 0); });

            // ---- gills: radial plates hanging from the underside; full, 3/4 and 1/2 length
            constexpr uint32_t GILLS = 192, SEGMENTS = 10;
            for (uint32_t g = 0; g < GILLS; ++g) {
                const float u = (static_cast<float>(g) + 0.5f) / GILLS;
                const float a = 2 * PI * u;
                const float start = g % 4 == 0 ? 0.0f : g % 2 == 0 ? 0.25f : 0.5f; // from the stem (w = 1 - s)
                const glm::vec3 side = glm::normalize(glm::vec3(-std::sin(a), 0, std::cos(a)) * 0.4f + glm::vec3(0, -1, 0));
                uint32_t prevTop = 0, prevBottom = 0;
                for (uint32_t k = 0; k <= SEGMENTS; ++k) {
                    const float s01 = start + (1.0f - start) * static_cast<float>(k) / SEGMENTS; // 0 stem .. 1 rim
                    const glm::vec3 upper = underPos(u, 1.0f - s01) + glm::vec3(0, 0.01f, 0);
                    const float span = (s01 - start) / (1.0f - start);
                    const float depth = capHeight * 0.26f * std::pow(std::sin(span * PI), 0.6f) *
                                        (start == 0.0f ? 1.0f : 0.8f);
                    const glm::vec3 lower = upper - glm::vec3(0, depth + 0.005f, 0);
                    const uint32_t t = mb.vertex(upper, side, gillColour * 0.7f, VegetationMaterial::LEAF);
                    const uint32_t b = mb.vertex(lower, side, gillColour * 1.1f, VegetationMaterial::LEAF);
                    if (k > 0) {
                        mb.triangle(prevTop, t, b);
                        mb.triangle(prevTop, b, prevBottom);
                    }
                    prevTop = t;
                    prevBottom = b;
                }
            }
        }
        /**
         * Vertex clustering: vertices in the same cell (edge `cell` m) merge (first one's attributes, mean position);
         * triangles that collapse are dropped. For solid rule-based meshes (mushroom) at a distance.
         */
        void decimate(VegetationMesh &mesh, const float cell) {
            std::unordered_map<uint64_t, uint32_t> cells;
            std::vector<uint32_t> remap(mesh.vertices.size());
            std::vector<VegetationVertex> out;
            std::vector<glm::vec4> sums;
            for (size_t i = 0; i < mesh.vertices.size(); ++i) {
                const glm::ivec3 c = glm::ivec3(glm::floor(mesh.vertices[i].position / cell));
                const uint64_t key = (static_cast<uint64_t>(static_cast<uint32_t>(c.x) & 0x1FFFFF) << 42) |
                                     (static_cast<uint64_t>(static_cast<uint32_t>(c.y) & 0x1FFFFF) << 21) |
                                     (static_cast<uint64_t>(static_cast<uint32_t>(c.z) & 0x1FFFFF));
                auto [it, inserted] = cells.try_emplace(key, static_cast<uint32_t>(out.size()));
                if (inserted) {
                    out.push_back(mesh.vertices[i]);
                    sums.emplace_back(0.0f);
                }
                sums[it->second] += glm::vec4(mesh.vertices[i].position, 1.0f);
                remap[i] = it->second;
            }
            for (size_t i = 0; i < out.size(); ++i) out[i].position = glm::vec3(sums[i]) / sums[i].w;
            std::vector<uint32_t> indices;
            for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
                const uint32_t a = remap[mesh.indices[t]], b = remap[mesh.indices[t + 1]], c = remap[mesh.indices[t + 2]];
                if (a != b && b != c && a != c) indices.insert(indices.end(), {a, b, c});
            }
            mesh.vertices = std::move(out);
            mesh.indices = std::move(indices);
        }

        // ---------------- rock ----------------

        /** Unit sphere of triangles of about the same size: an icosahedron split several times. */
        std::pair<std::vector<glm::vec3>, std::vector<glm::uvec3>> icosphere(const int32_t subdivisions) {
            std::vector<glm::vec3> verts;
            std::vector<glm::uvec3> faces;
            const float t = (1.0f + std::sqrt(5.0f)) * 0.5f;
            for (const glm::vec3 v: {glm::vec3(-1, t, 0), glm::vec3(1, t, 0), glm::vec3(-1, -t, 0), glm::vec3(1, -t, 0),
                                     glm::vec3(0, -1, t), glm::vec3(0, 1, t), glm::vec3(0, -1, -t), glm::vec3(0, 1, -t),
                                     glm::vec3(t, 0, -1), glm::vec3(t, 0, 1), glm::vec3(-t, 0, -1), glm::vec3(-t, 0, 1)}) {
                verts.push_back(glm::normalize(v));
            }
            faces = {{0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4}, {11, 10, 2},
                     {10, 7, 6}, {7, 1, 8}, {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9}, {4, 9, 5},
                     {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}};
            for (int32_t sdv = 0; sdv < subdivisions; ++sdv) {
                std::unordered_map<uint64_t, uint32_t> mid;
                const auto midpoint = [&](const uint32_t a, const uint32_t b) {
                    const uint64_t key = static_cast<uint64_t>(std::min(a, b)) << 32 | std::max(a, b);
                    if (const auto it = mid.find(key); it != mid.end()) return it->second;
                    verts.push_back(glm::normalize(verts[a] + verts[b]));
                    return mid[key] = static_cast<uint32_t>(verts.size() - 1);
                };
                std::vector<glm::uvec3> next;
                for (const glm::uvec3 f: faces) {
                    const uint32_t ab = midpoint(f.x, f.y), bc = midpoint(f.y, f.z), ca = midpoint(f.z, f.x);
                    next.push_back({f.x, ab, ca});
                    next.push_back({f.y, bc, ab});
                    next.push_back({f.z, ca, bc});
                    next.push_back({ab, bc, ca});
                }
                faces = std::move(next);
            }
            return {verts, faces};
        }

        /** Closed surface of rock material with smooth normals. shade(i): brightness of a vertex. */
        template<typename F>
            requires std::is_invocable_r_v<float, F, size_t>
        void addRockMesh(MeshBuilder &mb, const std::vector<glm::vec3> &positions, const std::vector<glm::uvec3> &faces,
                         const glm::vec3 color, F &&shade) {
            std::vector<glm::vec3> normals(positions.size(), glm::vec3(0));
            for (const glm::uvec3 f: faces) {
                const glm::vec3 n = glm::cross(positions[f.y] - positions[f.x], positions[f.z] - positions[f.x]);
                normals[f.x] += n;
                normals[f.y] += n;
                normals[f.z] += n;
            }
            const uint32_t base = static_cast<uint32_t>(mb.mesh.vertices.size());
            for (size_t i = 0; i < positions.size(); ++i) {
                mb.vertex(positions[i], normals[i], color * shade(i), VegetationMaterial::BARK);
            }
            for (const glm::uvec3 f: faces) mb.triangle(base + f.x, base + f.y, base + f.z);
        }

        /**
         * Boulder: subdivided icosahedron (LOD 0/1/2: 3/2/1 subdivisions = 1280/320/80 triangles) displaced by noise
         * (lumpy, a few flat facets), squashed, flat-bottomed and sunk into the ground. Rock material (BARK + the
         * instance's rock flag): the fragment shader applies the triplanar rock texture.
         */
        void buildRock(MeshBuilder &mb, const TreeSpecies &s, Rng &rng, const float height, const uint32_t lod) {
            const auto [verts, faces] = icosphere(lod == 0 ? 3 : (lod == 1 ? 2 : 1));
            const uint32_t noiseSeed = static_cast<uint32_t>(rng.uniform(0, 1e6f));
            const glm::vec3 squash = {rng.uniform(0.85f, 1.15f), rng.uniform(0.5f, 0.8f), rng.uniform(0.75f, 1.05f)};
            // flat facets: a few cut planes (fractured faces)
            glm::vec4 cuts[3];
            for (glm::vec4 &c: cuts) c = glm::vec4(rng.unitVector(), rng.uniform(0.72f, 0.88f));
            std::vector<glm::vec3> positions(verts.size());
            for (size_t i = 0; i < verts.size(); ++i) {
                const glm::vec3 d = verts[i];
                float r = 1.0f + 0.28f * calc::fbm(d * 1.4f + glm::vec3(3.1f), 3, noiseSeed) +
                          0.07f * calc::gradient_noise(d * 5.0f, noiseSeed + 7u);
                glm::vec3 p = d * r;
                for (const glm::vec4 &c: cuts) {
                    const float k = glm::dot(p, glm::vec3(c));
                    if (k > c.w) p -= glm::vec3(c) * (k - c.w) * 0.85f;
                }
                p *= squash;
                if (p.y < -0.25f) p.y = -0.25f + (p.y + 0.25f) * 0.25f; // flat bottom
                positions[i] = p * (height * 0.5f) + glm::vec3(0, height * 0.12f, 0);
            }
            addRockMesh(mb, positions, faces, s.barkColor, [&](const size_t i) {
                return (0.85f + 0.25f * glm::smoothstep(-0.2f, 0.6f, verts[i].y)) * rng.uniform(0.94f, 1.06f);
            });
        }

        // ---------------- hewn stones ----------------

        /**
         * Stone cut by people long ago: a box, or a column of drums (s.drums), with rounded edges, dents and chips.
         * The foot is at y = 0; broken columns end in a slanted fracture.
         */
        void buildHewnStone(MeshBuilder &mb, const TreeSpecies &s, Rng &rng, const float height, const uint32_t lod) {
            const auto [verts, faces] = icosphere(std::max((s.drums ? 3 : 4) - static_cast<int32_t>(lod), 1));
            const uint32_t noiseSeed = static_cast<uint32_t>(rng.uniform(0, 1e6f));
            const int32_t parts = s.drums ? std::max(static_cast<int32_t>(std::lround(height / 1.15f)), 1) : 1;
            const float partHeight = height / static_cast<float>(parts);
            const glm::vec2 slant = {rng.uniform(-0.6f, 0.6f), rng.uniform(-0.6f, 0.6f)};
            for (int32_t part = 0; part < parts; ++part) {
                const bool last = part + 1 == parts, capital = last && s.drums && !s.broken;
                const float taper = 1.0f - 0.12f * static_cast<float>(part) / static_cast<float>(parts);
                // the drums have shifted a little over time, the capital is a square slab
                const glm::vec3 half = {s.footprint.x * 0.5f * (capital ? 1.25f : taper), partHeight * 0.5f,
                                        s.footprint.y * 0.5f * (capital ? 1.25f : taper)};
                const glm::vec3 centre = {s.drums ? rng.uniform(-0.03f, 0.03f) : 0.0f, partHeight * (static_cast<float>(part) + 0.5f),
                                          s.drums ? rng.uniform(-0.03f, 0.03f) : 0.0f};
                std::vector<glm::vec3> positions(verts.size());
                for (size_t i = 0; i < verts.size(); ++i) {
                    // direction -> surface of a box (or cylinder) with rounded edges: the unit ball of a high p-norm
                    constexpr float POWER = 9.0f;
                    const glm::vec3 d = glm::abs(verts[i]);
                    const float around = s.drums && !capital ? std::pow(std::hypot(d.x, d.z), POWER)
                                                             : std::pow(d.x, POWER) + std::pow(d.z, POWER);
                    glm::vec3 p = verts[i] / std::pow(around + std::pow(d.y, POWER), 1.0f / POWER) * half;
                    const glm::vec3 at = p + centre;
                    const float worn = 0.10f * calc::gradient_noise(at * 0.9f, noiseSeed) +
                                       0.05f * calc::gradient_noise(at * 2.7f, noiseSeed + 1u) -
                                       0.14f * glm::smoothstep(0.25f, 0.55f, calc::gradient_noise(at * 1.6f, noiseSeed + 2u)); // chips
                    p += verts[i] * worn * (s.drums ? 0.6f : 1.0f);
                    if (last && s.broken && p.y > 0) p.y *= std::max(0.4f + glm::dot(slant, glm::vec2(p.x, p.z)), 0.05f);
                    positions[i] = p + centre;
                }
                addRockMesh(mb, positions, faces, s.barkColor, [&](size_t) { return rng.uniform(0.94f, 1.06f); });
            }
        }

        // ---------------- dripstones ----------------

        /**
         * Stalactite (root at y = 0, tip at -1), stalagmite (tip at +1) or column (0 .. 1), root radius 1: the instance
         * scales the radius and the length. Rings around the axis, swollen and dented by noise.
         */
        void buildDripstone(MeshBuilder &mb, const TreeSpecies &s, Rng &rng, const uint32_t lod) {
            const int32_t sides = lod == 0 ? 16 : (lod == 1 ? 8 : 5);
            const int32_t rings = lod == 0 ? 20 : (lod == 1 ? 9 : 4);
            const bool column = s.dripstone == DripstoneKind::COLUMN;
            const auto noiseSeed = static_cast<uint32_t>(rng.uniform(0, 1e6f));
            // u: 0 at the tip (column: at the foot), 1 at the root (column: at the ceiling)
            const auto radius = [&](const float u) {
                if (column) return 0.55f + 0.45f * std::pow(std::abs(2.0f * u - 1.0f), 1.5f);
                const float flare = glm::smoothstep(0.8f, 1.0f, u);

                // rounded ends: the drop at the tip of a stalactite is as wide as a straw, the splashes below build a dome
                if (s.dripstone == DripstoneKind::STALACTITE) {
                    return std::max(0.75f * std::pow(u, 0.75f), 0.055f * std::sqrt(std::min(u / 0.006f, 1.0f))) + 0.25f * flare * flare;
                }
                return 0.20f * std::sqrt(1.0f - std::pow(1.0f - std::min(u / 0.03f, 1.0f), 2.0f)) + 0.60f * std::pow(u, 0.62f) +
                       0.20f * flare * flare;
            };
            std::vector<glm::vec3> positions;
            for (int32_t i = 0; i <= rings; ++i) {
                float u = static_cast<float>(i) / static_cast<float>(rings);

                // finer toward the tip
                if (!column) u = std::pow(u, 2.4f);
                const float y = column ? u : s.dripstone == DripstoneKind::STALACTITE ? u - 1.0f : 1.0f - u;
                const float swell = 1.0f + 0.22f * calc::gradient_noise(glm::vec3(0.5f, u * 7.0f, 0.5f), noiseSeed);
                const glm::vec2 bend = 0.25f * glm::vec2(calc::gradient_noise(glm::vec3(1.5f, u * 2.0f, 0.3f), noiseSeed),
                                                         calc::gradient_noise(glm::vec3(4.5f, u * 2.0f, 0.3f), noiseSeed));
                for (int32_t k = 0; k < sides; ++k) {
                    const float a = static_cast<float>(k) / static_cast<float>(sides) * 6.2831853f;
                    const glm::vec2 d = {std::cos(a), std::sin(a)};
                    const float dents = 1.0f + 0.30f * calc::gradient_noise(glm::vec3(d * 1.4f, u * 3.0f), noiseSeed + 1u);
                    const glm::vec2 xz = d * (radius(u) * swell * dents) + bend * std::min(1.0f, 2.0f * radius(u));
                    positions.push_back({xz.x, y, xz.y});
                }
            }
            std::vector<glm::uvec3> faces;
            for (int32_t i = 0; i < rings; ++i) {
                for (int32_t k = 0; k < sides; ++k) {
                    const auto a = static_cast<uint32_t>(i * sides + k), b = static_cast<uint32_t>(i * sides + (k + 1) % sides);
                    const uint32_t c = a + static_cast<uint32_t>(sides), d = b + static_cast<uint32_t>(sides);
                    // the tip of a stalactite is below its root, the other two run the other way or start at the foot
                    if (s.dripstone == DripstoneKind::STALAGMITE) {
                        faces.push_back({a, b, c});
                        faces.push_back({b, d, c});
                    } else {
                        faces.push_back({a, c, b});
                        faces.push_back({b, c, d});
                    }
                }
            }
            std::vector<glm::vec3> normals(positions.size(), glm::vec3(0));
            for (const glm::uvec3 f: faces) {
                const glm::vec3 n = glm::cross(positions[f.y] - positions[f.x], positions[f.z] - positions[f.x]);
                for (const uint32_t v: {f.x, f.y, f.z}) normals[v] += n;
            }
            const auto base = static_cast<uint32_t>(mb.mesh.vertices.size());
            for (size_t i = 0; i < positions.size(); ++i) {
                const glm::vec3 n = glm::length(normals[i]) > 1e-9f ? normals[i] : glm::vec3(0, 1, 0);
                const float band = 1.0f + 0.10f * calc::gradient_noise(glm::vec3(2.5f, positions[i].y * 9.0f, 0.5f), noiseSeed);
                mb.vertex(positions[i], n, s.barkColor * band, VegetationMaterial::BARK);
            }
            for (const glm::uvec3 f: faces) mb.triangle(base + f.x, base + f.y, base + f.z);
            mb.mesh.height = 1.0f; // hanging ones, too
        }

        // ---------------- crystals, basalt columns ----------------

        /** Flat face with its own normal, turned away from inside. */
        void addFace(MeshBuilder &mb, const std::initializer_list<glm::vec3> points, const glm::vec3 inside, const glm::vec3 color) {
            const glm::vec3 *p = points.begin();
            glm::vec3 n = glm::cross(p[1] - p[0], p[2] - p[0]);
            const bool turned = glm::dot(n, p[0] - inside) < 0.0f;
            if (turned) n = -n;
            const auto first = static_cast<uint32_t>(mb.mesh.vertices.size());
            for (const glm::vec3 q: points) mb.vertex(q, n, color, VegetationMaterial::BARK);
            for (uint32_t i = 1; i + 1 < points.size(); ++i) {
                if (turned) mb.triangle(first, first + i + 1, first + i);
                else mb.triangle(first, first + i, first + i + 1);
            }
        }

        /** Six-sided prism from root along axis, flat faces. tip: height of its point (0: a flat top). */
        void addPrism(MeshBuilder &mb, const glm::vec3 root, const glm::vec3 axis, const float length, const float radius,
                      const float tip, const float turn, const glm::vec3 color) {
            const glm::vec3 side = glm::normalize(glm::cross(axis, std::abs(axis.y) < 0.9f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0)));
            const glm::vec3 other = glm::cross(axis, side);
            const auto corner = [&](const uint32_t k, const float along) {
                const float a = turn + static_cast<float>(k % 6) * 1.0471976f;

                // unequal sides, as grown
                const float r = radius * (1.0f + 0.16f * std::sin(static_cast<float>(k % 6) * 2.4f + turn * 5.0f));
                return root + axis * along + (side * std::cos(a) + other * std::sin(a)) * r;
            };
            const auto face = [&](const std::initializer_list<glm::vec3> points) { addFace(mb, points, root + axis * (0.5f * length), color); };
            const float shoulder = length - tip;
            const glm::vec3 point = root + axis * length;
            for (uint32_t k = 0; k < 6; ++k) {
                face({corner(k, 0.0f), corner(k + 1, 0.0f), corner(k + 1, shoulder), corner(k, shoulder)});
                if (tip > 0.0f) face({corner(k, shoulder), corner(k + 1, shoulder), point});
            }
            if (tip <= 0.0f) {
                face({corner(0, length), corner(1, length), corner(2, length), corner(3, length), corner(4, length), corner(5, length)});
            }
        }

        /** About 1 m high: crystals that fan out from one root (s.hanging: downward, s.sideways: toward +x). The same at every distance. */
        void buildCrystals(MeshBuilder &mb, const TreeSpecies &s, Rng &rng) {
            const uint32_t count = 6 + static_cast<uint32_t>(rng.uniform(0, 7));
            const float up = s.hanging ? -1.0f : 1.0f;
            for (uint32_t i = 0; i < count; ++i) {
                const float lean = i == 0 ? rng.uniform(0.0f, 0.25f) : rng.uniform(0.25f, 1.15f), around = rng.uniform(0, 2 * PI);
                const glm::vec3 grown = {std::sin(lean) * std::cos(around), up * std::cos(lean), std::sin(lean) * std::sin(around)};
                const glm::vec3 axis = s.sideways ? glm::vec3(grown.y, grown.x, grown.z) : grown;
                const float length = i == 0 ? 1.1f : rng.uniform(0.35f, 0.9f);
                const float radius = length * rng.uniform(0.07f, 0.15f);
                addPrism(mb, axis * -0.1f, axis, length, radius, radius * rng.uniform(1.2f, 2.2f), rng.uniform(0, 2 * PI),
                         s.barkColor * rng.uniform(0.8f, 1.2f));
            }

            // hanging ones, too
            mb.mesh.height = 1.0f;
        }

        /**
         * BASALT_PATCH columns side by side, their tops 0 .. 1 m high, their feet 3 m below. The outline is that of a
         * regular lattice (patches fit together, turned by any multiple of 60 degrees), the corners inside are shifted.
         * lod > 0: without the worn rims.
         */
        void buildBasalt(MeshBuilder &mb, const TreeSpecies &s, Rng &rng, const uint32_t lod) {
            constexpr int32_t RINGS = 2;
            constexpr float FOOT = -3.0f, CORNER = BASALT_PITCH * 0.57735027f;
            const auto seed = static_cast<uint32_t>(rng.uniform(0, 1e6f));
            const auto centre = [](const int32_t q, const int32_t r) {
                return BASALT_PITCH * glm::vec2(static_cast<float>(q) + 0.5f * static_cast<float>(r), 0.8660254f * static_cast<float>(r));
            };
            const auto inPatch = [](const int32_t q, const int32_t r) { return std::max({std::abs(q), std::abs(r), std::abs(q + r)}) <= RINGS; };
            const auto corner = [&](const int32_t q, const int32_t r, const int32_t k) {
                const float a = 0.5235988f + static_cast<float>(k) * 1.0471976f;
                const glm::vec2 at = centre(q, r) + CORNER * glm::vec2(std::cos(a), std::sin(a));

                // the two other columns that meet here
                constexpr std::array<glm::ivec2, 6> SIDES = {{{1, 0}, {0, 1}, {-1, 1}, {-1, 0}, {0, -1}, {1, -1}}};
                const glm::ivec2 one = SIDES[k], two = SIDES[(k + 1) % 6];
                if (!inPatch(q + one.x, r + one.y) || !inPatch(q + two.x, r + two.y)) return at;
                const uint32_t h = calc::hash_lattice({static_cast<int32_t>(std::lround(at.x * 50.0f)), static_cast<int32_t>(std::lround(at.y * 50.0f)), seed}, 176u);
                return at + 0.42f * CORNER * (glm::vec2(h & 0xFFFFu, h >> 16) / 65535.0f - 0.5f);
            };
            for (int32_t r = -RINGS; r <= RINGS; ++r) {
                for (int32_t q = -RINGS; q <= RINGS; ++q) {
                    if (!inPatch(q, r)) continue;
                    const float broken = rng.uniform(0, 1);
                    const float height = broken < 0.12f ? 0.02f : broken > 0.90f ? rng.uniform(0.75f, 1.0f) : rng.uniform(0.15f, 0.70f);
                    const glm::vec3 color = s.barkColor * rng.uniform(0.75f, 1.3f);
                    const glm::vec2 slant = {rng.uniform(-0.10f, 0.10f), rng.uniform(-0.10f, 0.10f)};
                    const glm::vec2 axis = centre(q, r);
                    const float rim = lod == 0 ? 0.045f : 0.0f;
                    std::array<glm::vec3, 6> foot, shoulder, top;
                    for (int32_t k = 0; k < 6; ++k) {
                        const glm::vec2 out = 0.985f * (corner(q, r, k) - axis);
                        const float level = height + glm::dot(slant, out);
                        foot[k] = {axis.x + out.x, FOOT, axis.y + out.y};
                        shoulder[k] = {axis.x + out.x, level - rim, axis.y + out.y};
                        top[k] = {axis.x + out.x * (1.0f - 2.0f * rim), level, axis.y + out.y * (1.0f - 2.0f * rim)};
                    }
                    const glm::vec3 inside = {axis.x, height - 0.5f, axis.y};
                    for (uint32_t k = 0; k < 6; ++k) {
                        const uint32_t next = (k + 1) % 6;
                        addFace(mb, {foot[k], foot[next], shoulder[next], shoulder[k]}, inside, color);
                        if (lod == 0) addFace(mb, {shoulder[k], shoulder[next], top[next], top[k]}, inside, color * 1.25f);
                    }
                    addFace(mb, {top[0], top[1], top[2], top[3], top[4], top[5]}, inside, color);
                }
            }
            mb.mesh.height = 1.0f;
        }

        // ---------------- mines ----------------

        const glm::vec3 IRON = {0.105f, 0.098f, 0.095f};

        /** A beam from one point to another. half: m, of its thickness toward side and across both */
        void addBeam(MeshBuilder &mb, const glm::vec3 from, const glm::vec3 to, const glm::vec3 side, const glm::vec2 half, const glm::vec3 color,
                     const VegetationMaterial material) {
            const glm::vec3 axis = to - from, a = glm::normalize(side - axis * (glm::dot(side, axis) / glm::dot(axis, axis)));
            const glm::vec3 b = glm::normalize(glm::cross(axis, a));
            const auto corner = [&](const uint32_t k) {
                return (k & 1u ? to : from) + a * (k & 2u ? half.x : -half.x) + b * (k & 4u ? half.y : -half.y);
            };
            constexpr std::array<std::array<uint32_t, 4>, 6> SIDES = {{{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}}};
            const size_t first = mb.mesh.vertices.size();
            for (const auto &s: SIDES) addFace(mb, {corner(s[0]), corner(s[1]), corner(s[2]), corner(s[3])}, 0.5f * (from + to), color);
            for (size_t i = first; i < mb.mesh.vertices.size(); ++i) {
                uint32_t &packed = mb.mesh.vertices[i].packed;
                packed = (packed & ~(3u << 30)) | static_cast<uint32_t>(material) << 30;
            }
        }

        /** A trunk without branches from one point to another, its ends sawn off. */
        void addPost(MeshBuilder &mb, const glm::vec3 from, const glm::vec3 to, const float radius, const uint32_t sides, const glm::vec3 color) {
            const glm::vec3 axis = glm::normalize(to - from), a = anyPerpendicular(axis), b = glm::cross(axis, a);
            const auto out = [&](const uint32_t k) {
                const float turn = 2.0f * PI * static_cast<float>(k) / static_cast<float>(sides);
                return a * std::cos(turn) + b * std::sin(turn);
            };
            const auto base = static_cast<uint32_t>(mb.mesh.vertices.size());
            for (uint32_t k = 0; k < sides; ++k) {
                mb.vertex(from + out(k) * radius, out(k), color, VegetationMaterial::BARK);
                mb.vertex(to + out(k) * radius * 0.92f, out(k), color, VegetationMaterial::BARK);
            }
            for (uint32_t k = 0; k < sides; ++k) {
                const uint32_t p = base + 2 * k, q = base + 2 * ((k + 1) % sides);
                mb.triangle(p, q, q + 1);
                mb.triangle(p, q + 1, p + 1);
            }
            for (const bool end: {false, true}) {
                const glm::vec3 n = end ? axis : -axis;
                const uint32_t middle = mb.vertex(end ? to : from, n, color * 1.5f, VegetationMaterial::BARK);
                for (uint32_t k = 0; k < sides; ++k) mb.vertex((end ? to + out(k) * radius * 0.92f : from + out(k) * radius), n, color * 1.5f, VegetationMaterial::BARK);
                for (uint32_t k = 0; k < sides; ++k) {
                    const uint32_t p = middle + 1 + k, q = middle + 1 + (k + 1) % sides;
                    if (end) mb.triangle(middle, p, q);
                    else mb.triangle(middle, q, p);
                }
            }
        }

        /** Two leaning posts, the cap on them and the boards that hold back the roof; the middle ones fell where the cap has broken. */
        void buildFrame(MeshBuilder &mb, const TreeSpecies &s, Rng &rng, const bool broken, const uint32_t lod) {
            constexpr float FOOT = 1.28f, HEAD = 1.02f, HEIGHT = 2.42f, RADIUS = 0.105f;
            const uint32_t sides = lod == 0 ? 10 : 5;
            const auto shade = [&] { return s.barkColor * rng.uniform(0.75f, 1.2f); };
            for (const float side: {-1.0f, 1.0f}) {
                const float slip = rng.uniform(-0.07f, 0.07f);
                addPost(mb, {slip, -0.9f, side * (FOOT + 0.06f)}, {-0.5f * slip, HEIGHT, side * HEAD}, RADIUS * rng.uniform(0.9f, 1.15f), sides, shade());
            }
            const float sag = broken ? rng.uniform(0.14f, 0.3f) : 0.0f, top = HEIGHT + 0.09f;
            const glm::vec3 middle = {rng.uniform(-0.05f, 0.05f), top - sag, rng.uniform(-0.2f, 0.2f)}, color = shade();
            addPost(mb, {0, top, -HEAD - 0.32f}, broken ? middle : glm::vec3(0, top, HEAD + 0.32f), 0.12f, sides, color);
            if (broken) addPost(mb, {0, top, HEAD + 0.32f}, middle + glm::vec3(0.03f, -0.05f, 0), 0.115f, sides, color);
            for (uint32_t k = 0; k < 5; ++k) {
                if (rng.uniform() < 0.3f || (broken && k > 0 && k < 4)) continue;
                const float z = -0.88f + 0.44f * static_cast<float>(k) + rng.uniform(-0.06f, 0.06f), skew = rng.uniform(-0.08f, 0.08f);
                const float y = HEIGHT + 0.24f, reach = rng.uniform(0.5f, 1.0f);
                addBeam(mb, {-reach, y, z - skew}, {reach, y + rng.uniform(-0.03f, 0.03f), z + skew}, {0, 0, 1}, {0.10f, 0.018f}, shade(), VegetationMaterial::BARK);
            }
        }

        /** Rails on sleepers, RAIL_LENGTH m long. grade: rise per m */
        void buildRails(MeshBuilder &mb, const TreeSpecies &s, Rng &rng, const float grade, const uint32_t lod) {
            constexpr float GAUGE = 0.30f, HALF = 0.5f * RAIL_LENGTH;
            constexpr uint32_t SLEEPERS = 5;
            const auto at = [&](const float x, const float y, const float z) { return glm::vec3(x, y + grade * x, z); };
            for (uint32_t k = 0; k < SLEEPERS; ++k) {
                const float x = RAIL_LENGTH * ((static_cast<float>(k) + 0.5f) / SLEEPERS - 0.5f) + rng.uniform(-0.06f, 0.06f), skew = rng.uniform(-0.05f, 0.05f);
                const float half = rng.uniform(0.50f, 0.62f);
                addBeam(mb, at(x - skew, 0.035f, -half), at(x + skew, 0.035f, half), {1, 0, 0}, {0.075f, 0.05f}, s.barkColor * rng.uniform(0.6f, 1.05f), VegetationMaterial::BARK);
            }
            for (const float z: {-GAUGE, GAUGE}) {
                addBeam(mb, at(-HALF, 0.125f, z), at(HALF, 0.125f, z), {0, 0, 1}, {0.022f, 0.045f}, IRON, VegetationMaterial::FLESH);
                if (lod == 0) addBeam(mb, at(-HALF, 0.088f, z), at(HALF, 0.088f, z), {0, 0, 1}, {0.042f, 0.007f}, IRON, VegetationMaterial::FLESH);
            }
        }

        /** An iron tub on four wheels, in some of them still ore. */
        void buildWagon(MeshBuilder &mb, const TreeSpecies &s, Rng &rng, const uint32_t lod) {
            constexpr float LOW = 0.42f, HIGH = 1.08f, WHEEL = 0.15f, RAIL = 0.17f;
            const glm::vec2 foot = {0.48f, 0.27f}, rim = {0.72f, 0.45f};
            constexpr std::array<glm::vec2, 4> CORNERS = {{{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}};
            const auto corner = [&](const uint32_t k, const float inward, const bool top) {
                const glm::vec2 at = CORNERS[k % 4] * ((top ? rim : foot) - inward);
                return glm::vec3(at.x, top ? HIGH : LOW + inward, at.y);
            };
            const size_t first = mb.mesh.vertices.size();
            const glm::vec3 centre = {0, 0.5f * (LOW + HIGH), 0};
            for (uint32_t k = 0; k < 4; ++k) {
                addFace(mb, {corner(k, 0, false), corner(k + 1, 0, false), corner(k + 1, 0, true), corner(k, 0, true)}, centre, IRON);

                // inside: seen from the middle
                const glm::vec3 outside = corner(k, -3.0f, true) + corner(k + 1, -3.0f, true);
                addFace(mb, {corner(k, 0.02f, false), corner(k + 1, 0.02f, false), corner(k + 1, 0.02f, true), corner(k, 0.02f, true)}, outside, IRON * 0.8f);
            }
            addFace(mb, {corner(0, 0, false), corner(1, 0, false), corner(2, 0, false), corner(3, 0, false)}, centre, IRON);
            addFace(mb, {corner(0, 0.02f, false), corner(1, 0.02f, false), corner(2, 0.02f, false), corner(3, 0.02f, false)}, {0, 0, 0}, IRON * 0.8f);
            for (size_t i = first; i < mb.mesh.vertices.size(); ++i) mb.mesh.vertices[i].packed |= static_cast<uint32_t>(VegetationMaterial::FLESH) << 30;
            for (uint32_t k = 0; k < 4; ++k) addBeam(mb, corner(k, 0, true), corner(k + 1, 0, true), {0, 1, 0}, {0.03f, 0.022f}, IRON, VegetationMaterial::FLESH);
            for (const float z: {-0.24f, 0.24f}) addBeam(mb, {-0.62f, LOW - 0.05f, z}, {0.62f, LOW - 0.05f, z}, {0, 0, 1}, {0.05f, 0.05f}, s.barkColor, VegetationMaterial::BARK);
            const uint32_t sides = lod == 0 ? 14 : 6;
            for (uint32_t k = 0; k < 4; ++k) {
                const glm::vec3 hub = {k & 1u ? 0.33f : -0.33f, RAIL + WHEEL, k & 2u ? 0.30f : -0.30f};
                const auto edge = [&](const uint32_t j, const float z) {
                    const float turn = 2.0f * PI * static_cast<float>(j) / static_cast<float>(sides);
                    return hub + glm::vec3(WHEEL * std::cos(turn), WHEEL * std::sin(turn), z);
                };
                const size_t start = mb.mesh.vertices.size();
                for (uint32_t j = 0; j < sides; ++j) {
                    addFace(mb, {edge(j, -0.025f), edge(j + 1, -0.025f), edge(j + 1, 0.025f), edge(j, 0.025f)}, hub, IRON);
                    for (const float z: {-0.025f, 0.025f}) addFace(mb, {hub + glm::vec3(0, 0, z), edge(j, z), edge(j + 1, z)}, hub, IRON);
                }
                for (size_t i = start; i < mb.mesh.vertices.size(); ++i) mb.mesh.vertices[i].packed |= static_cast<uint32_t>(VegetationMaterial::FLESH) << 30;
            }
            if (rng.uniform() < 0.35f) return;

            // the heap: a grid over the tub, highest in the middle
            constexpr uint32_t N = 7;
            const auto lumps = static_cast<uint32_t>(rng.uniform(0, 1e6f));
            const auto heap = [&](const uint32_t i, const uint32_t j) {
                const glm::vec2 u = 2.0f * glm::vec2(i, j) / static_cast<float>(N - 1) - 1.0f;
                const uint32_t h = calc::hash_lattice({static_cast<int32_t>(i), static_cast<int32_t>(j), 5}, lumps);
                const float lump = static_cast<float>(h & 255u) / 255.0f;
                const glm::vec2 inner = 1.0f - u * u;
                const float high = HIGH - 0.12f + 0.20f * inner.x * inner.y + 0.09f * lump * std::min(inner.x, inner.y);
                return glm::vec3(u.x * (rim.x - 0.03f), high, u.y * (rim.y - 0.03f));
            };
            for (uint32_t j = 0; j + 1 < N; ++j) {
                for (uint32_t i = 0; i + 1 < N; ++i) {
                    const glm::vec3 color = glm::vec3(0.16f, 0.12f, 0.095f) * rng.uniform(0.6f, 1.5f);
                    addFace(mb, {heap(i, j), heap(i + 1, j), heap(i, j + 1)}, {0, 0, 0}, color);
                    addFace(mb, {heap(i + 1, j), heap(i + 1, j + 1), heap(i, j + 1)}, {0, 0, 0}, color * 1.15f);
                }
            }
        }

        void buildMineWork(MeshBuilder &mb, const TreeSpecies &s, Rng &rng, const uint32_t lod) {
            switch (s.mineWork) {
                case MineWork::FRAME: buildFrame(mb, s, rng, false, lod); break;
                case MineWork::BROKEN_FRAME: buildFrame(mb, s, rng, true, lod); break;
                case MineWork::RAILS: buildRails(mb, s, rng, 0.0f, lod); break;
                case MineWork::CLIMBING_RAILS: buildRails(mb, s, rng, calc::MINE_GRADE, lod); break;
                case MineWork::WAGON: buildWagon(mb, s, rng, lod); break;
            }
        }

        // ---------------- fallen log / driftwood ----------------

        /** rng: behind the draw of the length. */
        FallenTrunk drawTrunk(Rng &rng, const float length) {
            FallenTrunk trunk = {.length = length};
            trunk.radius = length * rng.uniform(0.035f, 0.05f);
            trunk.bend = rng.uniform(-0.06f, 0.06f) * length;
            return trunk;
        }

        /** A fallen trunk lying along x: tapered, slightly bent cylinder (bark), broken ends, 0-3 branch stubs. The
         *  species height range is the length; the radius follows it. */
        void buildLog(MeshBuilder &mb, const TreeSpecies &s, Rng &rng, const float length, const uint32_t lod) {
            Rng story = rng;
            const int32_t sides = lod == 0 ? 10 : (lod == 1 ? 7 : 5);
            const int32_t rings = lod == 0 ? 9 : 4;
            const FallenTrunk trunk = drawTrunk(rng, length);
            const float r0 = trunk.radius;
            const auto centre = [&trunk](const float u) {
                const glm::vec2 there = trunk.axis(u);
                return glm::vec3(there.x, 0.0f, there.y);
            };
            const uint32_t base = static_cast<uint32_t>(mb.mesh.vertices.size());
            for (int32_t i = 0; i <= rings; ++i) {
                const float u = static_cast<float>(i) / rings;
                const float r = r0 * (1.0f - 0.35f * u) * (1.0f + 0.08f * std::sin(u * 17.0f));
                const glm::vec3 c = centre(u) + glm::vec3(0, r * 0.8f, 0); // sunk a little into the ground
                for (int32_t k = 0; k < sides; ++k) {
                    const float a = static_cast<float>(k) / sides * 6.2831853f;
                    const glm::vec3 n = {0.0f, std::cos(a), std::sin(a)};
                    const float rough = 1.0f + 0.06f * calc::gradient_noise(glm::vec3(u * 9.0f, a, 1.7f), 11u);
                    const float moss = s.barkColor.r < 0.45f ? glm::smoothstep(0.3f, 0.9f, n.y) * 0.5f : 0.0f;
                    const glm::vec3 col = glm::mix(s.barkColor, glm::vec3(0.16f, 0.24f, 0.08f), moss) * rng.uniform(0.92f, 1.06f);
                    mb.vertex(c + n * r * rough, n, col, VegetationMaterial::BARK);
                }
            }
            for (int32_t i = 0; i < rings; ++i) {
                for (int32_t k = 0; k < sides; ++k) {
                    const uint32_t a = base + i * sides + k, b = base + i * sides + (k + 1) % sides;
                    mb.triangle(a, b + sides, b);
                    mb.triangle(a, a + sides, b + sides);
                }
            }
            // broken ends: jagged caps (pale heartwood)
            for (int32_t end = 0; end < 2; ++end) {
                const float u = static_cast<float>(end);
                const float r = r0 * (1.0f - 0.35f * u);
                const glm::vec3 c = centre(u) + glm::vec3(0, r * 0.8f, 0) + glm::vec3(end ? 1.0f : -1.0f, 0, 0) * r * 0.3f;
                const glm::vec3 n = {end ? 1.0f : -1.0f, 0, 0};
                const uint32_t ci = mb.vertex(c, n, s.barkColor * 1.6f, VegetationMaterial::BARK);
                const uint32_t ring = base + end * rings * sides;
                for (int32_t k = 0; k < sides; ++k) {
                    if (end) mb.triangle(ci, ring + k, ring + (k + 1) % sides);
                    else mb.triangle(ci, ring + (k + 1) % sides, ring + k);
                }
            }
            // branch stubs
            const uint32_t stubs = static_cast<uint32_t>(rng.uniform(0, 3.99f));
            for (uint32_t b = 0; b < stubs && lod < 2; ++b) {
                const float u = rng.uniform(0.25f, 0.85f);
                const float a = rng.uniform(0.3f, 2.8f);
                const glm::vec3 dir = glm::normalize(glm::vec3(rng.uniform(-0.4f, 0.4f), std::sin(a), std::cos(a)));
                const float r = r0 * 0.3f;
                const glm::vec3 c0 = centre(u) + glm::vec3(0, r0 * 0.8f, 0);
                const glm::vec3 c1 = c0 + dir * (r0 * rng.uniform(1.5f, 3.5f));
                const glm::vec3 side = glm::normalize(glm::cross(dir, glm::vec3(1, 0, 0)));
                const glm::vec3 up = glm::cross(side, dir);
                const uint32_t sb = static_cast<uint32_t>(mb.mesh.vertices.size());
                for (uint32_t k = 0; k < 4; ++k) {
                    const float t = static_cast<float>(k) / 4 * 6.2831853f;
                    const glm::vec3 n = side * std::cos(t) + up * std::sin(t);
                    mb.vertex(c0 + n * r, n, s.barkColor, VegetationMaterial::BARK);
                    mb.vertex(c1 + n * r * 0.5f, n, s.barkColor, VegetationMaterial::BARK);
                }
                for (uint32_t k = 0; k < 4; ++k) {
                    const uint32_t a0 = sb + k * 2, a1 = sb + ((k + 1) % 4) * 2;
                    mb.triangle(a0, a1, a1 + 1);
                    mb.triangle(a0, a1 + 1, a0 + 1);
                }
            }

            // bracket fungi on the flanks of about every second log in the forest
            const uint32_t rows = s.beachOnly || lod > 1 ? 0 : static_cast<uint32_t>(story.uniform(0.0f, 2.2f) * story.uniform(0.6f, 1.6f));
            for (uint32_t k = 0; k < rows; ++k) {
                const float u = story.uniform(0.15f, 0.85f), a = (k % 2 ? 1.0f : -1.0f) * story.uniform(0.75f, 1.35f);
                const float r = r0 * (1.0f - 0.35f * u);
                const glm::vec3 out = {0.0f, std::cos(a), std::sin(a)};
                const glm::vec3 up = glm::normalize(glm::vec3(0, 1, 0) - 0.9f * out.y * out);
                addBrackets(mb.mesh, 90u + k + static_cast<uint32_t>(1000.0f * u), lod, centre(u) + glm::vec3(0, 0.8f * r, 0) + 0.96f * r * out, out, up, story.uniform(0.7f, 1.2f),
                            r, true);
            }
        }

        // ---------------- cactus ----------------

        /** Saguaro: ribbed column with 0-4 arms that leave sideways and turn up; ribs 14-20, rounded tops. */
        void buildCactus(MeshBuilder &mb, const TreeSpecies &s, Rng &rng, const float height, const uint32_t lod) {
            const int32_t ribs = 14 + static_cast<int32_t>(rng.uniform(0, 6.99f));
            const int32_t sides = lod == 0 ? ribs * 3 : (lod == 1 ? ribs : 7);
            const float ribDepth = lod == 2 ? 0.0f : 0.07f;
            const float trunkRadius = height * rng.uniform(0.045f, 0.06f);
            const auto tube = [&](const std::vector<glm::vec3> &points, const float r0, const float r1) {
                glm::vec3 dir = glm::normalize(points[1] - points[0]);
                glm::vec3 side = anyPerpendicular(dir);
                int32_t previous = -1;
                const size_t count = points.size();
                for (size_t k = 0; k < count; ++k) {
                    const glm::vec3 next = k + 1 < count ? points[k + 1] : points[k] + dir;
                    const glm::vec3 newDir = glm::normalize(next - (k > 0 ? points[k - 1] : points[k]));
                    side = glm::normalize(side - newDir * glm::dot(side, newDir));
                    dir = newDir;
                    const glm::vec3 up = glm::cross(dir, side);
                    const float t = static_cast<float>(k) / static_cast<float>(count - 1);
                    // rounded top: the last 30 % closes like a quarter ellipse
                    const float cap = t > 0.7f ? std::sqrt(std::max(0.0f, 1.0f - std::pow((t - 0.7f) / 0.3f, 2.0f))) : 1.0f;
                    const float radius = glm::mix(r0, r1, t) * std::max(cap, 0.02f);
                    const int32_t ring = static_cast<int32_t>(mb.mesh.vertices.size());
                    for (int32_t j = 0; j < sides; ++j) {
                        const float a = 2 * PI * static_cast<float>(j) / static_cast<float>(sides);
                        const float rib = std::cos(a * static_cast<float>(ribs));
                        const glm::vec3 radial = side * std::cos(a) + up * std::sin(a);
                        const glm::vec3 tangent = -side * std::sin(a) + up * std::cos(a);
                        const glm::vec3 n = glm::normalize(radial + tangent * (0.6f * std::sin(a * static_cast<float>(ribs))) * (ribDepth > 0 ? 1.0f : 0.0f) +
                                                           dir * (1.0f - cap));
                        const glm::vec3 colour = s.barkColor * (0.82f + 0.28f * (rib * 0.5f + 0.5f));
                        mb.vertex(points[k] + radial * radius * (1.0f + ribDepth * rib), n, colour, VegetationMaterial::BARK);
                    }
                    if (previous >= 0) {
                        for (int32_t j = 0; j < sides; ++j) {
                            const uint32_t a0 = previous + j, a1 = previous + (j + 1) % sides;
                            const uint32_t b0 = ring + j, b1 = ring + (j + 1) % sides;
                            mb.triangle(a0, b0, b1);
                            mb.triangle(a0, b1, a1);
                        }
                    }
                    previous = ring;
                }
            };
            const int32_t rings = lod == 0 ? 28 : (lod == 1 ? 12 : 6);
            const glm::vec3 lean = glm::vec3(rng.uniform(-1, 1), 0, rng.uniform(-1, 1)) * 0.04f * height;
            std::vector<glm::vec3> trunk;
            for (int32_t i = 0; i <= rings; ++i) {
                const float t = static_cast<float>(i) / rings;
                trunk.push_back(glm::vec3(0, -0.2f + (height + 0.2f) * t, 0) + lean * t * t);
            }
            tube(trunk, trunkRadius * 1.05f, trunkRadius * 0.9f);
            const uint32_t arms = static_cast<uint32_t>(rng.uniform(0, 4.99f));
            for (uint32_t a = 0; a < arms; ++a) {
                const float angle = rng.uniform(0, 2 * PI);
                const glm::vec3 out = {std::cos(angle), 0, std::sin(angle)};
                const float y0 = height * rng.uniform(0.3f, 0.62f);
                const float reach = trunkRadius * rng.uniform(2.6f, 4.0f);
                const float rise = height * rng.uniform(0.18f, 0.35f);
                const glm::vec3 p0 = glm::vec3(0, y0, 0) + lean * (y0 / height) * (y0 / height);
                const glm::vec3 p1 = p0 + out * reach;               // bezier control: elbow
                const glm::vec3 p2 = p0 + out * reach + glm::vec3(0, rise, 0);
                std::vector<glm::vec3> arm;
                const int32_t armRings = std::max(5, rings * 2 / 3);
                for (int32_t i = 0; i <= armRings; ++i) {
                    const float t = static_cast<float>(i) / armRings;
                    arm.push_back((1 - t) * (1 - t) * p0 + 2 * (1 - t) * t * p1 + t * t * p2);
                }
                tube(arm, trunkRadius * 0.62f, trunkRadius * 0.55f);
            }
        }
    } // namespace

    const std::vector<TreeSpecies> &defaultSpecies() {
        static const std::vector<TreeSpecies> species = [] {
            std::vector<TreeSpecies> v;
            TreeSpecies oak;
            oak.name = "참나무";
            oak.height = {14, 19};
            oak.crownBase = 0.28f;
            oak.crownRadius = 0.42f;
            oak.attractors = 1100;
            oak.tropism = {0, 0.12f, 0};
            oak.barkColor = {0.27f, 0.22f, 0.17f};
            oak.leafColor = {0.17f, 0.33f, 0.09f};
            oak.leafSize = 0.56f;
            oak.leavesPerTip = 7;
            oak.targetTriangles = 42000;
            v.push_back(oak);

            TreeSpecies birch;
            birch.name = "자작나무";
            birch.height = {15, 21};
            birch.crownBase = 0.4f;
            birch.crownRadius = 0.24f;
            birch.crownShape = CrownShape::COLUMN;
            birch.attractors = 1100;
            birch.segment = 0.35f;
            birch.tropism = {0, 0.35f, 0};
            birch.barkColor = {0.68f, 0.67f, 0.64f};
            birch.birchBark = true;
            birch.leafColor = {0.33f, 0.46f, 0.12f};
            birch.leafSize = 0.35f;
            birch.leavesPerTip = 16;
            birch.leafRadiusLimit = 0.025f;
            birch.slenderness = 60;
            birch.targetTriangles = 30000;
            v.push_back(birch);

            TreeSpecies spruce;
            spruce.name = "가문비나무";
            spruce.archetype = TreeArchetype::CONIFER;
            spruce.height = {18, 26};
            spruce.crownBase = 0.12f;
            spruce.crownRadius = 0.2f;
            spruce.segment = 0.3f;
            spruce.tipRadius = 0.008f;
            spruce.barkColor = {0.25f, 0.18f, 0.13f};
            spruce.leafColor = {0.08f, 0.20f, 0.10f};
            spruce.leafSize = 0.18f;
            spruce.leavesPerTip = 5;
            spruce.leafRadiusLimit = 0.02f;
            spruce.slenderness = 55;
            spruce.targetTriangles = 45000;
            v.push_back(spruce);

            TreeSpecies acacia;
            acacia.name = "아카시아";
            acacia.height = {8, 12};
            acacia.crownBase = 0.45f;
            acacia.crownRadius = 0.75f;
            acacia.crownShape = CrownShape::UMBRELLA;
            acacia.attractors = 800;
            acacia.segment = 0.35f;
            acacia.slenderness = 35;
            acacia.tropism = {0, 0.05f, 0};
            acacia.barkColor = {0.30f, 0.25f, 0.20f};
            acacia.leafColor = {0.24f, 0.33f, 0.11f};
            acacia.leafSize = 0.40f;
            acacia.leavesPerTip = 9;
            acacia.targetTriangles = 28000;
            v.push_back(acacia);

            TreeSpecies palm;
            palm.name = "야자수";
            palm.archetype = TreeArchetype::PALM;
            palm.height = {9, 14};
            palm.barkColor = {0.42f, 0.36f, 0.27f};
            palm.leafColor = {0.20f, 0.38f, 0.10f};
            v.push_back(palm);

            TreeSpecies mushroom;
            mushroom.name = "거대 버섯 (동굴)";
            mushroom.archetype = TreeArchetype::MUSHROOM;
            mushroom.height = {7, 12};
            mushroom.barkColor = {0.80f, 0.76f, 0.68f}; // stem
            mushroom.leafColor = {0.46f, 0.20f, 0.33f}; // cap (dark centre -> lighter rim)
            v.push_back(mushroom);

            TreeSpecies shrub;
            shrub.name = "덤불 (관목)";
            shrub.height = {1.4f, 2.6f};
            shrub.crownBase = 0.08f;
            shrub.crownRadius = 0.85f;
            shrub.crownShape = CrownShape::DOME;
            shrub.stems = 6;
            shrub.attractors = 900;
            shrub.segment = 0.11f;
            shrub.tropism = {0, 0.08f, 0};
            shrub.tipRadius = 0.004f;
            shrub.barkColor = {0.30f, 0.25f, 0.19f};
            shrub.leafColor = {0.15f, 0.30f, 0.08f};
            shrub.leafSize = 0.17f;
            shrub.leavesPerTip = 6;
            shrub.leafRadiusLimit = 0.012f;
            shrub.targetTriangles = 9000;
            shrub.understory = true;
            v.push_back(shrub);

            // ---- pool expansion (biomes need >= 5 species each, design §3.4) ----
            const auto broadleaf = [](const char *name, glm::vec2 height, float crownBase, float crownRadius,
                                      CrownShape shape, glm::vec3 bark, glm::vec3 leaf, float leafSize, int32_t target) {
                TreeSpecies t;
                t.name = name;
                t.height = height;
                t.crownBase = crownBase;
                t.crownRadius = crownRadius;
                t.crownShape = shape;
                t.barkColor = bark;
                t.leafColor = leaf;
                t.leafSize = leafSize;
                t.leavesPerTip = 7;
                t.targetTriangles = target;
                return t;
            };
            TreeSpecies maple = broadleaf("단풍나무", {12, 18}, 0.3f, 0.45f, CrownShape::ELLIPSOID, {0.33f, 0.27f, 0.22f},
                                          {0.20f, 0.34f, 0.08f}, 0.5f, 36000);
            maple.attractors = 1000;
            maple.tropism = {0, 0.15f, 0};
            v.push_back(maple); // 7

            TreeSpecies beech = broadleaf("너도밤나무", {20, 28}, 0.42f, 0.33f, CrownShape::ELLIPSOID, {0.45f, 0.44f, 0.41f},
                                          {0.22f, 0.38f, 0.10f}, 0.48f, 40000);
            beech.segment = 0.5f;
            v.push_back(beech); // 8

            TreeSpecies pine = broadleaf("소나무", {16, 24}, 0.40f, 0.29f, CrownShape::TIERS, {0.42f, 0.26f, 0.18f},
                                         {0.13f, 0.25f, 0.09f}, 0.42f, 34000);
            pine.needleLeaves = true;
            pine.leavesPerTip = 9;
            pine.tropism = {0, 0.1f, 0};
            pine.attractors = 2200;
            pine.slenderness = 34;
            v.push_back(pine); // 9

            TreeSpecies fir = spruce;
            fir.name = "전나무";
            fir.height = {16, 26};
            fir.crownBase = 0.08f;
            fir.crownRadius = 0.17f;
            fir.barkColor = {0.32f, 0.30f, 0.28f};
            fir.leafColor = {0.06f, 0.17f, 0.08f};
            v.push_back(fir); // 10

            TreeSpecies larch = spruce;
            larch.name = "낙엽송";
            larch.height = {14, 22};
            larch.crownBase = 0.2f;
            larch.crownRadius = 0.2f;
            larch.leafColor = {0.28f, 0.42f, 0.12f};
            larch.leavesPerTip = 3;
            larch.targetTriangles = 30000;
            v.push_back(larch); // 11

            TreeSpecies dwarfBirch = shrub;
            dwarfBirch.name = "난쟁이 자작";
            dwarfBirch.height = {0.5f, 1.1f};
            dwarfBirch.crownRadius = 0.9f;
            dwarfBirch.stems = 5;
            dwarfBirch.segment = 0.06f;
            dwarfBirch.leafSize = 0.09f;
            dwarfBirch.leafColor = {0.24f, 0.34f, 0.10f};
            dwarfBirch.targetTriangles = 5000;
            v.push_back(dwarfBirch); // 12

            TreeSpecies krummholz = spruce;
            krummholz.name = "눈잣나무";
            krummholz.height = {1.2f, 2.6f};
            krummholz.crownBase = 0.02f;
            krummholz.crownRadius = 0.55f;
            krummholz.segment = 0.15f;
            krummholz.leafSize = 0.14f;
            krummholz.targetTriangles = 9000;
            krummholz.understory = true;
            v.push_back(krummholz); // 13

            TreeSpecies kapok = broadleaf("케이폭", {30, 42}, 0.45f, 0.3f, CrownShape::UMBRELLA, {0.50f, 0.48f, 0.42f},
                                          {0.16f, 0.32f, 0.08f}, 0.7f, 45000);
            kapok.attractors = 1200;
            kapok.segment = 0.7f;
            kapok.slenderness = 24;
            v.push_back(kapok); // 14

            TreeSpecies banyan = broadleaf("반얀나무", {16, 24}, 0.3f, 0.55f, CrownShape::ELLIPSOID, {0.40f, 0.36f, 0.30f},
                                           {0.12f, 0.28f, 0.07f}, 0.55f, 45000);
            banyan.stems = 3;
            banyan.segment = 0.55f;
            v.push_back(banyan); // 15

            TreeSpecies treeFern = palm;
            treeFern.name = "나무고사리";
            treeFern.height = {3, 6};
            treeFern.fronds = 14;
            treeFern.frondLength = 2.2f;
            treeFern.trunkRadius = 0.12f;
            treeFern.barkColor = {0.20f, 0.16f, 0.12f};
            treeFern.leafColor = {0.18f, 0.40f, 0.10f};
            treeFern.understory = true;
            v.push_back(treeFern); // 16

            TreeSpecies baobab = broadleaf("바오밥", {10, 16}, 0.62f, 0.35f, CrownShape::UMBRELLA, {0.52f, 0.45f, 0.38f},
                                           {0.22f, 0.33f, 0.10f}, 0.35f, 22000);
            baobab.pipeExponent = 1.6f;
            baobab.slenderness = 9;
            baobab.tipRadius = 0.03f;
            baobab.leavesPerTip = 4;
            v.push_back(baobab); // 17

            TreeSpecies cactus;
            cactus.name = "사와로 선인장";
            cactus.archetype = TreeArchetype::CACTUS;
            cactus.height = {4, 11};
            cactus.barkColor = {0.22f, 0.34f, 0.16f};
            v.push_back(cactus); // 18

            TreeSpecies yucca = palm;
            yucca.name = "유카";
            yucca.height = {1.5f, 4.0f};
            yucca.fronds = 64;
            yucca.frondLength = 0.9f;
            yucca.stiffFronds = true;
            yucca.trunkRadius = 0.1f;
            yucca.barkColor = {0.35f, 0.30f, 0.22f};
            yucca.leafColor = {0.35f, 0.42f, 0.22f};
            v.push_back(yucca); // 19

            TreeSpecies dryBush = shrub;
            dryBush.name = "마른 덤불";
            dryBush.height = {0.8f, 1.6f};
            dryBush.leafSize = 0.08f;
            dryBush.leavesPerTip = 3;
            dryBush.barkColor = {0.38f, 0.34f, 0.29f};
            dryBush.leafColor = {0.30f, 0.33f, 0.18f};
            dryBush.targetTriangles = 6000;
            v.push_back(dryBush); // 20

            TreeSpecies dead = broadleaf("고사목", {5, 10}, 0.35f, 0.35f, CrownShape::ELLIPSOID, {0.42f, 0.40f, 0.36f},
                                         {0, 0, 0}, 0.1f, 9000);
            dead.leafless = true;
            dead.attractors = 400;
            v.push_back(dead); // 21

            TreeSpecies willow = broadleaf("버드나무", {10, 15}, 0.2f, 0.5f, CrownShape::ELLIPSOID, {0.32f, 0.28f, 0.22f},
                                           {0.30f, 0.42f, 0.12f}, 0.3f, 38000);
            willow.tropism = {0, -0.3f, 0};
            willow.leavesPerTip = 9;
            willow.slenderness = 32;
            v.push_back(willow); // 22

            TreeSpecies cypress = spruce;
            cypress.name = "낙우송";
            cypress.height = {18, 28};
            cypress.crownBase = 0.3f;
            cypress.crownRadius = 0.22f;
            cypress.slenderness = 35;
            cypress.barkColor = {0.40f, 0.30f, 0.24f};
            cypress.leafColor = {0.20f, 0.33f, 0.12f};
            v.push_back(cypress); // 23

            // climate fitness (T deg C, H 0..1): (min, optimum, max)
            struct Fit {
                const char *name;
                glm::vec3 t, h;
            };
            static constexpr Fit FITS[] = {
                    {"참나무", {4, 14, 25}, {0.25f, 0.7f, 1.01f}},     {"자작나무", {-8, 6, 19}, {0.28f, 0.6f, 0.99f}},
                    {"가문비나무", {-12, 1, 13}, {0.3f, 0.65f, 1.01f}}, {"아카시아", {18, 28, 42}, {0.06f, 0.4f, 0.68f}},
                    {"야자수", {19, 29, 42}, {0.28f, 0.8f, 1.01f}},     {"덤불 (관목)", {-9, 16, 40}, {0.12f, 0.55f, 1.01f}},
                    {"단풍나무", {3, 12, 21}, {0.42f, 0.75f, 1.01f}},   {"너도밤나무", {5, 13, 21}, {0.48f, 0.8f, 1.01f}},
                    {"소나무", {-6, 8, 23}, {0.22f, 0.5f, 0.82f}},      {"전나무", {-9, 0, 11}, {0.45f, 0.75f, 1.01f}},
                    {"낙엽송", {-14, -3, 7}, {0.28f, 0.55f, 0.85f}},    {"난쟁이 자작", {-16, -6, 5}, {0.18f, 0.5f, 0.95f}},
                    {"눈잣나무", {-16, -6, 7}, {0.15f, 0.5f, 0.95f}},   {"케이폭", {21, 28, 42}, {0.62f, 0.9f, 1.01f}},
                    {"반얀나무", {19, 27, 42}, {0.58f, 0.85f, 1.01f}},  {"나무고사리", {15, 25, 37}, {0.68f, 0.92f, 1.01f}},
                    {"바오밥", {20, 29, 42}, {0.1f, 0.35f, 0.58f}},     {"사와로 선인장", {19, 32, 48}, {-0.01f, 0.08f, 0.32f}},
                    {"유카", {14, 28, 44}, {-0.01f, 0.15f, 0.38f}},     {"마른 덤불", {8, 30, 48}, {-0.01f, 0.18f, 0.56f}},
                    {"고사목", {-16, 20, 48}, {-0.01f, 0.15f, 0.52f}},  {"버드나무", {3, 16, 31}, {0.66f, 0.95f, 1.01f}},
                    {"낙우송", {9, 20, 33}, {0.76f, 0.95f, 1.01f}},
            };
            for (TreeSpecies &t: v) {
                for (const Fit &f: FITS) {
                    if (t.name == f.name) {
                        t.temperature = f.t;
                        t.humidity = f.h;
                    }
                }
            }
            for (const char *u: {"난쟁이 자작", "마른 덤불", "덤불 (관목)", "눈잣나무", "나무고사리"}) {
                for (TreeSpecies &t: v) if (t.name == u) t.understory = true;
            }
            for (TreeSpecies &t: v) {
                if (t.archetype == TreeArchetype::MUSHROOM) {
                    t.cave = true;
                    t.kind = InstanceKind::MUSHROOM;
                }
            }

            // boulders: every climate, two sizes (stones with the understory, boulders with the trees)
            TreeSpecies stone;
            stone.name = "바위";
            stone.archetype = TreeArchetype::ROCK;
            stone.height = {0.35f, 1.3f};
            stone.barkColor = {0.40f, 0.38f, 0.35f};
            stone.temperature = {-80, 5, 80};
            stone.humidity = {-1.0f, 0.3f, 2.0f};
            stone.understory = true;
            stone.rock = true;
            stone.abundance = 0.45f;
            v.push_back(stone);
            TreeSpecies boulder = stone;
            boulder.name = "큰 바위";
            boulder.height = {1.8f, 4.5f};
            boulder.understory = false;
            boulder.abundance = 0.12f;
            v.push_back(boulder);
            // scree: small sharp stones on mountain flanks (below cliffs), many of them
            TreeSpecies scree = stone;
            scree.name = "너덜 돌";
            scree.height = {0.25f, 0.8f};
            scree.barkColor = {0.46f, 0.44f, 0.41f};
            scree.mountainOnly = true;
            scree.abundance = 1.6f;
            v.push_back(scree);
            // fallen logs in forests (mossy), driftwood on beaches (bleached)
            TreeSpecies log;
            log.name = "쓰러진 통나무";
            log.archetype = TreeArchetype::LOG;
            log.height = {4.0f, 9.0f};
            log.barkColor = {0.24f, 0.20f, 0.15f};
            log.temperature = {-8, 12, 34};
            log.humidity = {0.35f, 0.75f, 1.3f};
            log.understory = true;
            log.abundance = 0.25f;
            v.push_back(log);
            TreeSpecies drift = log;
            drift.name = "유목";
            drift.height = {2.0f, 6.0f};
            drift.barkColor = {0.64f, 0.60f, 0.54f};
            drift.temperature = {-10, 15, 40};
            drift.humidity = {-1.0f, 0.5f, 2.0f};
            drift.beachOnly = true;
            drift.abundance = 2.5f;
            v.push_back(drift);
            // dripstones: placed by placeCaveObjects in limestone caves, never by climate
            TreeSpecies drip;
            drip.archetype = TreeArchetype::DRIPSTONE;
            drip.height = {1.0f, 1.0f};
            drip.barkColor = {0.58f, 0.52f, 0.43f};
            drip.cave = true;
            drip.rock = true;
            drip.kind = InstanceKind::WET_ROCK;
            for (const auto &[name, kind]: {std::pair{"종유석", DripstoneKind::STALACTITE},
                                            std::pair{"석순", DripstoneKind::STALAGMITE},
                                            std::pair{"석주", DripstoneKind::COLUMN}}) {
                drip.name = name;
                drip.dripstone = kind;
                drip.hanging = kind == DripstoneKind::STALACTITE;
                v.push_back(drip);
            }
            // hewn stones: placed by placeRuins, never by climate. The first three stand up to the same height
            const auto hewn = [&v, &stone](const char *name, const glm::vec2 height, const glm::vec2 footprint, const bool drums,
                                           const bool broken) {
                TreeSpecies t = stone;
                t.name = name;
                t.archetype = TreeArchetype::HEWN_STONE;
                t.height = height;
                t.footprint = footprint;
                t.drums = drums;
                t.broken = broken;
                t.barkColor = {0.46f, 0.44f, 0.39f};
                t.understory = false;
                t.structure = true;
                v.push_back(t);
            };
            hewn("선돌", {8.2f, 8.2f}, {1.8f, 0.95f}, false, false);
            hewn("돌기둥", {8.2f, 8.2f}, {1.05f, 1.05f}, true, false);
            hewn("덮개돌", {0.75f, 0.75f}, {5.6f, 1.05f}, false, false);
            hewn("부러진 돌기둥", {1.6f, 3.4f}, {1.05f, 1.05f}, true, true);
            hewn("석재", {0.8f, 1.0f}, {1.9f, 1.0f}, false, false);
            // autumn forest and cherry grove: narrow climates with a high weight, they rule there and mix at the edges
            const auto coloured = [&v](const char *model, const char *name, const glm::vec3 leaf, const glm::vec3 temperature,
                                       const glm::vec3 humidity, const float abundance) {
                TreeSpecies t = *std::ranges::find(v, std::string(model), &TreeSpecies::name);
                t.name = name;
                t.leafColor = leaf;
                t.temperature = temperature;
                t.humidity = humidity;
                t.abundance = abundance;
                v.push_back(t);
            };
            constexpr glm::vec3 AUTUMN_T = {2.5f, 7, 11}, AUTUMN_H = {0.36f, 0.48f, 0.62f};
            coloured("단풍나무", "붉은 단풍나무", {0.55f, 0.09f, 0.03f}, AUTUMN_T, AUTUMN_H, 6);
            coloured("참나무", "주황 참나무", {0.62f, 0.24f, 0.05f}, AUTUMN_T, AUTUMN_H, 5);
            coloured("자작나무", "노란 자작나무", {0.60f, 0.50f, 0.07f}, AUTUMN_T, AUTUMN_H, 5);
            // red : green tells pink from yellow and orange, see leafBlue
            coloured("단풍나무", "벚나무", {0.88f, 0.51f, 0.56f}, {13, 17, 21.5f}, {0.42f, 0.53f, 0.66f}, 12);
            v.back().leafSize = 0.29f; // the cards with small leaves
            v.back().leavesPerTip = 14;
            v.back().height = {8, 13};
            v.back().crownRadius = 0.6f;
            v.back().crownBase = 0.25f;
            v.back().crownShape = CrownShape::DOME;
            v.back().barkColor = {0.26f, 0.19f, 0.17f};

            // bamboo: red close to green, the flesh material glows where green exceeds red
            TreeSpecies bamboo;
            bamboo.name = "대나무";
            bamboo.archetype = TreeArchetype::BAMBOO;
            bamboo.height = {9, 15};
            bamboo.barkColor = {0.31f, 0.36f, 0.11f};
            bamboo.leafColor = {0.27f, 0.42f, 0.10f};
            bamboo.leafSize = 0.22f;
            bamboo.temperature = {16, 21, 26};
            bamboo.humidity = {0.54f, 0.70f, 0.86f};
            bamboo.abundance = 40;
            v.push_back(bamboo);

            // the species below grow only where a flora names them (BIOME_FLORA)
            constexpr glm::vec3 NOWHERE = {90, 91, 92}, ANY = {-1.0f, 0.5f, 2.0f};
            const auto variant = [&](const char *model, const char *name, const glm::vec3 leaf, const glm::vec3 bark) -> TreeSpecies & {
                coloured(model, name, leaf, NOWHERE, ANY, 1.0f);
                v.back().barkColor = bark;
                return v.back();
            };
            variant("가문비나무", "눈 덮인 가문비", {0.09f, 0.17f, 0.10f}, {0.25f, 0.18f, 0.13f});
            variant("단풍나무", "은행나무", {0.66f, 0.52f, 0.05f}, {0.36f, 0.31f, 0.25f}).crownRadius = 0.32f;
            TreeSpecies &redwood = variant("가문비나무", "세쿼이아", {0.09f, 0.20f, 0.08f}, {0.36f, 0.19f, 0.12f});
            redwood.height = {42, 62};
            redwood.crownBase = 0.36f;
            redwood.crownRadius = 0.15f;
            redwood.segment = 0.62f;
            redwood.leafSize = 0.55f;
            redwood.slenderness = 21;

            // foliage close to the trunk, too: the inner branches of a tree of this size are thick
            redwood.leafRadiusLimit = 0.05f;
            TreeSpecies &mossOak = variant("참나무", "이끼 낀 참나무", {0.15f, 0.31f, 0.07f}, {0.14f, 0.20f, 0.06f});
            mossOak.height = {11, 16};
            mossOak.crownRadius = 0.5f;
            mossOak.slenderness = 28;
            TreeSpecies &mangrove = variant("반얀나무", "맹그로브", {0.13f, 0.31f, 0.08f}, {0.34f, 0.27f, 0.21f});
            mangrove.height = {5, 9};
            mangrove.crownBase = 0.4f;
            mangrove.crownRadius = 0.5f;
            mangrove.stems = 7;
            mangrove.segment = 0.3f;
            mangrove.leafSize = 0.3f;
            mangrove.targetTriangles = 20000;
            TreeSpecies &olive = variant("참나무", "올리브나무", {0.30f, 0.36f, 0.20f}, {0.36f, 0.32f, 0.27f});
            olive.height = {4, 7};
            olive.crownRadius = 0.55f;
            olive.leafSize = 0.2f;
            olive.leavesPerTip = 12;
            olive.slenderness = 18;
            olive.targetTriangles = 20000;
            TreeSpecies &cypressTree = variant("가문비나무", "사이프러스", {0.09f, 0.19f, 0.08f}, {0.33f, 0.27f, 0.21f});
            cypressTree.height = {10, 17};
            cypressTree.crownBase = 0.03f;
            cypressTree.crownRadius = 0.085f;
            cypressTree.targetTriangles = 24000;
            TreeSpecies &dryTree = variant("참나무", "건기 활엽수", {0.40f, 0.36f, 0.11f}, {0.42f, 0.36f, 0.28f});
            dryTree.height = {9, 14};
            dryTree.leavesPerTip = 4;
            variant("사와로 선인장", "어린 선인장", {0, 0, 0}, {0.27f, 0.36f, 0.17f}).height = {0.8f, 2.4f};
            v.back().understory = true;
            variant("바위", "화산암", {0, 0, 0}, {0.10f, 0.09f, 0.09f});
            variant("바위", "석회암", {0, 0, 0}, {0.52f, 0.51f, 0.47f});
            TreeSpecies &coral = variant("덤불 (관목)", "가지 산호", {0, 0, 0}, {0.78f, 0.30f, 0.26f});
            coral.height = {0.5f, 1.3f};
            coral.leafless = true;
            coral.stems = 8;
            coral.tipRadius = 0.022f;
            coral.attractors = 260;
            coral.seaFloor = true;
            TreeSpecies &paleCoral = variant("가지 산호", "흰 산호", {0, 0, 0}, {0.74f, 0.66f, 0.42f});
            paleCoral.height = {0.4f, 0.9f};
            variant("바위", "뇌산호", {0, 0, 0}, {0.55f, 0.42f, 0.22f}).seaFloor = true;
            TreeSpecies &iceberg = variant("큰 바위", "빙산", {0, 0, 0}, {0.80f, 0.88f, 0.93f});
            iceberg.height = {7, 26};
            iceberg.afloat = true;

            // the other caves
            for (const auto &[model, name]: {std::pair{"종유석", "고드름"}, std::pair{"석순", "얼음 석순"}, std::pair{"석주", "얼음 기둥"}}) {
                TreeSpecies &ice = variant(model, name, {0, 0, 0}, {0.42f, 0.70f, 0.88f});
                ice.barkColor = {0.42f, 0.70f, 0.88f};
                ice.kind = InstanceKind::ICE;
            }
            TreeSpecies prisms;
            prisms.archetype = TreeArchetype::PRISMS;
            prisms.height = {1.0f, 1.0f};
            prisms.cave = true;
            prisms.rock = true;
            const auto prism = [&](const char *name, const InstanceKind kind, const glm::vec3 color, const bool hanging) {
                prisms.name = name;
                prisms.kind = kind;
                prisms.barkColor = color;
                prisms.hanging = hanging;
                v.push_back(prisms);
            };
            prism("수정", InstanceKind::CRYSTAL, {0.7f, 0.7f, 0.7f}, false);
            prism("매달린 수정", InstanceKind::CRYSTAL, {0.7f, 0.7f, 0.7f}, true);
            prism("현무암 주상절리", InstanceKind::DRY_ROCK, {0.016f, 0.016f, 0.016f}, false);
            TreeSpecies &fallen = variant("큰 바위", "동굴 바위", {0, 0, 0}, {0.44f, 0.39f, 0.37f});
            fallen.barkColor = {0.44f, 0.39f, 0.37f};
            fallen.cave = true;
            fallen.kind = InstanceKind::DRY_ROCK;
            prisms.sideways = true;
            prism("벽 수정", InstanceKind::CRYSTAL, {0.7f, 0.7f, 0.7f}, false);

            // the mines
            TreeSpecies work;
            work.archetype = TreeArchetype::MINE_WORK;
            work.height = {1.0f, 1.0f};
            work.cave = true;
            work.kind = InstanceKind::TIMBER;
            work.barkColor = {0.17f, 0.135f, 0.10f};
            work.material = MaterialLayer::REDWOOD_BARK;
            for (const auto &[name, kind]: {std::pair{"갱도 버팀목", MineWork::FRAME}, std::pair{"부러진 버팀목", MineWork::BROKEN_FRAME},
                                            std::pair{"갱도 레일", MineWork::RAILS}, std::pair{"사갱 레일", MineWork::CLIMBING_RAILS}, std::pair{"광차", MineWork::WAGON}}) {
                work.name = name;
                work.mineWork = kind;
                v.push_back(work);
            }

            // the scans closest to them. Shrubs, cacti, corals and mushrooms keep the computed bark
            for (TreeSpecies &t: v) if (t.rock) t.material = MaterialLayer::ROCK;
            struct Skin {
                uint32_t material;
                std::vector<const char *> names;
            };
            const std::vector<Skin> skins = {
                    {MaterialLayer::PINE_BARK, {"소나무", "가문비나무", "전나무", "낙엽송", "눈잣나무", "눈 덮인 가문비"}},
                    {MaterialLayer::OAK_BARK, {"참나무", "주황 참나무", "이끼 낀 참나무", "아카시아", "건기 활엽수", "올리브나무", "버드나무", "은행나무", "쓰러진 통나무"}},
                    {MaterialLayer::PALM_BARK, {"야자수", "유카", "나무고사리"}},
                    {MaterialLayer::REDWOOD_BARK, {"세쿼이아", "낙우송", "사이프러스", "고사목", "유목"}},
                    {MaterialLayer::PLANE_BARK, {"단풍나무", "붉은 단풍나무", "너도밤나무", "케이폭", "반얀나무", "맹그로브", "바오밥"}},
                    {MaterialLayer::CHERRY_BARK, {"벚나무"}},
                    {MaterialLayer::BIRCH_BARK, {"자작나무", "노란 자작나무"}},
                    {MaterialLayer::LIMESTONE, {"석회암", "종유석", "석순", "석주", "선돌", "돌기둥", "덮개돌", "부러진 돌기둥", "석재"}},
                    {MaterialLayer::LAVA_ROCK, {"화산암", "현무암 주상절리"}},
                    {MaterialLayer::SNOW, {"빙산", "고드름", "얼음 석순", "얼음 기둥"}},
            };
            for (const auto &[material, names]: skins) {
                for (const char *name: names) std::ranges::find(v, std::string(name), &TreeSpecies::name)->material = material;
            }

            // from here on only additions: the numbers of the species are seeds

            // what lies at the foot of things
            TreeSpecies lying;
            lying.archetype = TreeArchetype::MOUND;
            lying.height = {1.0f, 1.0f};
            lying.structure = true;
            lying.kind = InstanceKind::GROUND;
            lying.material = MaterialLayer::SOIL;
            for (const auto &[name, kind]: {std::pair{"낙엽 더미", MoundKind::LITTER}, std::pair{"밑동 풀", MoundKind::GRASS}, std::pair{"돌 부스러기", MoundKind::SCREE},
                                            std::pair{"이끼 두둑", MoundKind::MOSS}, std::pair{"바람 더미", MoundKind::DRIFT}}) {
                for (uint32_t size = 0; size < 3; ++size) {
                    lying.name = std::string(name) + " " + std::to_string(size + 1);
                    lying.moundKind = static_cast<uint32_t>(kind);
                    lying.moundSize = size;
                    v.push_back(lying);
                }
            }
            lying.name = "마른 웅덩이";
            lying.archetype = TreeArchetype::MUD_PLATES;
            lying.footprint = {1.7f, 0.25f};
            v.push_back(lying);

            // the twigs that near leaf cards open into, and what grows on trunks. Never placed by a climate
            for (const LeafShape shape: {LeafShape::OVATE, LeafShape::SMALL, LeafShape::OAK, LeafShape::MAPLE, LeafShape::GINKGO, LeafShape::BIRCH, LeafShape::LANCE}) {
                TreeSpecies twig;
                twig.name = "잎가지 " + std::to_string(static_cast<uint32_t>(shape));
                twig.archetype = TreeArchetype::TWIG;
                twig.structure = true;
                twig.kind = InstanceKind::TWIG;
                twig.leafShape = shape;
                v.push_back(twig);
            }
            for (const auto &[name, part]: {std::pair{"부러진 가지", TrunkPart::STUB}, std::pair{"옹이", TrunkPart::KNOT}, std::pair{"선반버섯", TrunkPart::BRACKETS},
                                            std::pair{"덩굴", TrunkPart::CLIMBER}, std::pair{"늘어진 덩굴", TrunkPart::LIANA}}) {
                TreeSpecies grown;
                grown.name = name;
                grown.archetype = TreeArchetype::TRUNK_PART;
                grown.structure = true;
                grown.kind = InstanceKind::PART;
                grown.trunkPart = part;
                v.push_back(grown);
            }

            // the leaves of each kind
            const std::vector<std::pair<LeafShape, std::vector<const char *>>> leaves = {
                    {LeafShape::OAK, {"참나무", "주황 참나무", "이끼 낀 참나무"}},
                    {LeafShape::MAPLE, {"단풍나무", "붉은 단풍나무"}},
                    {LeafShape::GINKGO, {"은행나무"}},
                    {LeafShape::BIRCH, {"자작나무", "노란 자작나무"}},
                    {LeafShape::LANCE, {"버드나무", "올리브나무"}},
                    {LeafShape::SMALL, {"덤불 (관목)", "난쟁이 자작", "마른 덤불", "벚나무"}},
            };
            for (const auto &[shape, names]: leaves) {
                for (const char *name: names) std::ranges::find(v, std::string(name), &TreeSpecies::name)->leafShape = shape;
            }
            for (TreeSpecies &t: v) if (t.archetype == TreeArchetype::CONIFER || t.needleLeaves) t.leafShape = LeafShape::NEEDLES;

            // the mounds that placeBurrows places
            TreeSpecies burrow;
            burrow.name = "굴";
            burrow.archetype = TreeArchetype::BURROW;
            burrow.height = {1.0f, 1.0f};
            burrow.structure = true;
            burrow.understory = true;
            burrow.rock = true;
            burrow.kind = InstanceKind::GROUND;
            burrow.barkColor = {0.150f, 0.118f, 0.084f};
            burrow.material = MaterialLayer::SOIL;
            v.push_back(burrow);

            // hangs in the forks of trees (VegetationLibrary)
            TreeSpecies nest = burrow;
            nest.name = "둥지";
            nest.archetype = TreeArchetype::NEST;
            nest.rock = false;
            nest.kind = InstanceKind::PLANT;
            nest.barkColor = {0.190f, 0.150f, 0.110f};

            // fibres: no lichen grows on twigs that were carried there this year
            nest.material = MaterialLayer::PALM_BARK;
            v.push_back(nest);

            return v;
        }();
        return species;
    }

    const std::vector<FloraEntry> &floraOf(const Biome biome) {
        struct Flora {
            Biome biome;
            const char *species;
            float weight;
        };
        static constexpr Flora BIOME_FLORA[] = {
                {Biome::POLAR_DESERT, "바위", 1},
                {Biome::MOSS_TUNDRA, "난쟁이 자작", 3}, {Biome::MOSS_TUNDRA, "바위", 1}, {Biome::MOSS_TUNDRA, "낙엽송", 1},
                {Biome::SNOWY_TAIGA, "눈 덮인 가문비", 6}, {Biome::SNOWY_TAIGA, "가문비나무", 1}, {Biome::SNOWY_TAIGA, "눈잣나무", 1},
                {Biome::SNOWY_TAIGA, "바위", 0.5f}, {Biome::SNOWY_TAIGA, "쓰러진 통나무", 0.4f},
                {Biome::BIRCH, "자작나무", 8}, {Biome::BIRCH, "소나무", 0.6f}, {Biome::BIRCH, "덤불 (관목)", 1}, {Biome::BIRCH, "바위", 0.4f},
                {Biome::BIRCH, "쓰러진 통나무", 0.3f},
                {Biome::REDWOOD, "세쿼이아", 6}, {Biome::REDWOOD, "전나무", 0.8f}, {Biome::REDWOOD, "덤불 (관목)", 2},
                {Biome::REDWOOD, "쓰러진 통나무", 1.2f}, {Biome::REDWOOD, "나무고사리", 0.6f},
                {Biome::TEMPERATE_RAINFOREST, "전나무", 3}, {Biome::TEMPERATE_RAINFOREST, "가문비나무", 2}, {Biome::TEMPERATE_RAINFOREST, "이끼 낀 참나무", 2},
                {Biome::TEMPERATE_RAINFOREST, "나무고사리", 1.2f}, {Biome::TEMPERATE_RAINFOREST, "덤불 (관목)", 2}, {Biome::TEMPERATE_RAINFOREST, "쓰러진 통나무", 1},
                {Biome::MOSS_FOREST, "이끼 낀 참나무", 5}, {Biome::MOSS_FOREST, "자작나무", 0.6f}, {Biome::MOSS_FOREST, "바위", 3},
                {Biome::MOSS_FOREST, "쓰러진 통나무", 1}, {Biome::MOSS_FOREST, "덤불 (관목)", 0.6f},
                {Biome::HEATH, "소나무", 1}, {Biome::HEATH, "바위", 1}, {Biome::HEATH, "난쟁이 자작", 1.5f},
                {Biome::GINKGO, "은행나무", 9}, {Biome::GINKGO, "너도밤나무", 0.5f}, {Biome::GINKGO, "덤불 (관목)", 1}, {Biome::GINKGO, "바위", 0.4f},
                {Biome::DUNES, "바위", 1},
                {Biome::GRAVEL_DESERT, "바위", 4}, {Biome::GRAVEL_DESERT, "마른 덤불", 1},
                {Biome::CACTUS_DESERT, "사와로 선인장", 6}, {Biome::CACTUS_DESERT, "유카", 2}, {Biome::CACTUS_DESERT, "어린 선인장", 4},
                {Biome::CACTUS_DESERT, "마른 덤불", 3}, {Biome::CACTUS_DESERT, "바위", 1},
                {Biome::MEDITERRANEAN, "올리브나무", 4}, {Biome::MEDITERRANEAN, "사이프러스", 2}, {Biome::MEDITERRANEAN, "소나무", 1},
                {Biome::MEDITERRANEAN, "덤불 (관목)", 3}, {Biome::MEDITERRANEAN, "마른 덤불", 1.5f}, {Biome::MEDITERRANEAN, "석회암", 1.5f},
                {Biome::BAOBAB, "바오밥", 6}, {Biome::BAOBAB, "아카시아", 1}, {Biome::BAOBAB, "마른 덤불", 2}, {Biome::BAOBAB, "덤불 (관목)", 1},
                {Biome::RED_SAVANNA, "아카시아", 5}, {Biome::RED_SAVANNA, "고사목", 0.6f}, {Biome::RED_SAVANNA, "마른 덤불", 3}, {Biome::RED_SAVANNA, "바위", 0.6f},
                {Biome::DRY_FOREST, "건기 활엽수", 5}, {Biome::DRY_FOREST, "고사목", 1.4f}, {Biome::DRY_FOREST, "아카시아", 1},
                {Biome::DRY_FOREST, "마른 덤불", 3}, {Biome::DRY_FOREST, "덤불 (관목)", 1},
                {Biome::CLOUD_FOREST, "이끼 낀 참나무", 4}, {Biome::CLOUD_FOREST, "반얀나무", 1.5f}, {Biome::CLOUD_FOREST, "나무고사리", 5},
                {Biome::CLOUD_FOREST, "덤불 (관목)", 2}, {Biome::CLOUD_FOREST, "쓰러진 통나무", 0.8f},
                {Biome::PEAT_BOG, "소나무", 1}, {Biome::PEAT_BOG, "고사목", 1}, {Biome::PEAT_BOG, "난쟁이 자작", 3},
                {Biome::VOLCANIC, "화산암", 6}, {Biome::VOLCANIC, "마른 덤불", 0.4f},
                {Biome::KARST, "반얀나무", 2}, {Biome::KARST, "이끼 낀 참나무", 1}, {Biome::KARST, "야자수", 0.7f}, {Biome::KARST, "덤불 (관목)", 3},
                {Biome::KARST, "나무고사리", 1.5f}, {Biome::KARST, "석회암", 1},
                {Biome::CANYON, "고사목", 1}, {Biome::CANYON, "유카", 1}, {Biome::CANYON, "마른 덤불", 2}, {Biome::CANYON, "바위", 2},
                {Biome::ICE_SHELF, "빙산", 1},
                {Biome::MANGROVE, "맹그로브", 1}, {Biome::MANGROVE, "덤불 (관목)", 0.4f}, {Biome::MANGROVE, "유목", 0.4f},
                {Biome::CORAL_COAST, "야자수", 1}, {Biome::CORAL_COAST, "유목", 1}, {Biome::CORAL_COAST, "덤불 (관목)", 0.5f},
                {Biome::CORAL_COAST, "가지 산호", 3}, {Biome::CORAL_COAST, "흰 산호", 2}, {Biome::CORAL_COAST, "뇌산호", 3},
                {Biome::BLACK_BEACH, "화산암", 3}, {Biome::BLACK_BEACH, "유목", 0.5f},
                {Biome::REEDS, "버드나무", 1}, {Biome::REEDS, "쓰러진 통나무", 1},
                {Biome::OASIS, "야자수", 1}, {Biome::OASIS, "덤불 (관목)", 2}, {Biome::OASIS, "유카", 0.3f},
                {Biome::HOT_SPRINGS, "석회암", 1}, {Biome::HOT_SPRINGS, "화산암", 1},
        };
        static const std::vector<std::vector<FloraEntry>> floras = [] {
            std::vector<std::vector<FloraEntry>> all(static_cast<size_t>(Biome::COUNT));
            const auto &species = defaultSpecies();
            for (const Flora &f: BIOME_FLORA) {
                const auto found = std::ranges::find(species, std::string(f.species), &TreeSpecies::name);
                if (found == species.end()) throw std::logic_error(std::string("no species ") + f.species);
                all[static_cast<size_t>(f.biome)].push_back({static_cast<uint32_t>(found - species.begin()), f.weight});
            }
            return all;
        }();
        return floras[static_cast<size_t>(biome)];
    }

    VegetationMesh generateGrassTuft(const uint32_t worldSeed, const uint32_t variant) {
        if (variant >= GRASS_SPECIAL) {
            [[maybe_unused]] const uint32_t kind = (variant - GRASS_SPECIAL) / 4;

            if (kind < static_cast<uint32_t>(GroundPiece::COUNT)) return generateGroundPiece(worldSeed, static_cast<GroundPiece>(kind), (variant - GRASS_SPECIAL) % 4);

            if (kind == 15) return generateWaterWeed(seedOf(worldSeed, 0xFFFFu, variant), (variant - GRASS_SPECIAL) % 4);

            // nothing to see
            VegetationMesh none;
            none.vertices.resize(1);
            none.indices.resize(3 * GRASS_TUFT_TRIANGLES);
            return none;
        }
        Rng rng(seedOf(worldSeed, 0xFFFFu, variant));
        struct Style {
            glm::vec2 width, lean, height;
            float baseWidth, midWidth, midHeight, topHeight;
            glm::vec3 tip, base;
        };
        // 0-3 meadow (fresh, deep, dry, olive), 4 savanna, 5 tundra, 6 reed, 7 fern, 8 seagrass (variant 11), 9 lavender (variant 12),
        // 10 heather (variant 13), 11 cotton grass (variant 14), 12 the stems of the flowers (variants 8-10)
        static constexpr Style STYLES[13] = {
                {{0.024f, 0.036f}, {0.15f, 0.50f}, {0.6f, 1.0f}, 1.0f, 0.75f, 0.6f, 1.0f, {0.36f, 0.56f, 0.14f}, {0.13f, 0.25f, 0.06f}},
                {{0.024f, 0.036f}, {0.15f, 0.50f}, {0.6f, 1.0f}, 1.0f, 0.75f, 0.6f, 1.0f, {0.22f, 0.42f, 0.10f}, {0.08f, 0.19f, 0.04f}},
                {{0.024f, 0.036f}, {0.15f, 0.50f}, {0.6f, 1.0f}, 1.0f, 0.75f, 0.6f, 1.0f, {0.55f, 0.54f, 0.22f}, {0.19f, 0.24f, 0.09f}},
                {{0.024f, 0.036f}, {0.15f, 0.50f}, {0.6f, 1.0f}, 1.0f, 0.75f, 0.6f, 1.0f, {0.34f, 0.44f, 0.16f}, {0.12f, 0.20f, 0.06f}},
                {{0.022f, 0.032f}, {0.08f, 0.25f}, {0.8f, 1.0f}, 1.0f, 0.7f, 0.6f, 1.0f, {0.66f, 0.55f, 0.27f}, {0.30f, 0.26f, 0.12f}},
                {{0.05f, 0.07f}, {0.30f, 0.50f}, {0.6f, 1.0f}, 1.0f, 0.8f, 0.55f, 1.0f, {0.44f, 0.41f, 0.22f}, {0.20f, 0.17f, 0.10f}},
                {{0.018f, 0.028f}, {0.02f, 0.10f}, {0.8f, 1.0f}, 0.35f, 0.8f, 0.6f, 1.0f, {0.42f, 0.50f, 0.20f}, {0.16f, 0.22f, 0.08f}},
                {{0.13f, 0.17f}, {0.75f, 1.00f}, {0.8f, 1.0f}, 0.3f, 1.0f, 0.55f, 0.32f, {0.22f, 0.42f, 0.10f}, {0.09f, 0.19f, 0.05f}},
                {{0.013f, 0.020f}, {0.05f, 0.35f}, {0.5f, 1.0f}, 1.0f, 1.1f, 0.6f, 1.0f, {0.17f, 0.27f, 0.07f}, {0.05f, 0.09f, 0.03f}},
                {{0.010f, 0.014f}, {0.08f, 0.34f}, {0.75f, 1.0f}, 1.0f, 0.8f, 0.6f, 1.0f, {0.34f, 0.40f, 0.24f}, {0.15f, 0.20f, 0.10f}},
                {{0.020f, 0.028f}, {0.30f, 0.80f}, {0.55f, 1.0f}, 1.0f, 0.9f, 0.6f, 1.0f, {0.26f, 0.27f, 0.13f}, {0.15f, 0.11f, 0.07f}},
                {{0.010f, 0.014f}, {0.06f, 0.30f}, {0.65f, 1.0f}, 1.0f, 0.8f, 0.6f, 1.0f, {0.42f, 0.44f, 0.22f}, {0.20f, 0.20f, 0.10f}},
                {{0.012f, 0.018f}, {0.10f, 0.45f}, {0.6f, 1.0f}, 1.0f, 0.75f, 0.6f, 1.0f, {0.30f, 0.50f, 0.13f}, {0.12f, 0.24f, 0.06f}},
        };
        // 8-10: flowering meadow tuft (buttercup, daisy, cranesbill): 3 stems, each with a square head on top, 12-14: 3 stems
        // that end in a spike of flowers (lavender, heather, cotton grass). flowers.glsl cuts both into shape
        const bool flowering = variant >= 8 && variant <= 10;
        const Style &st = STYLES[flowering ? 12 : variant >= 11 ? variant - 3 : variant];
        MeshBuilder mb;
        struct Head {
            glm::vec3 color;
            glm::vec2 radius;
        };
        static constexpr Head HEADS[3] = {{{0.95f, 0.76f, 0.08f}, {0.055f, 0.080f}},
                                          {{0.93f, 0.92f, 0.88f}, {0.075f, 0.105f}},
                                          {{0.50f, 0.32f, 0.80f}, {0.065f, 0.095f}}};
        struct Spike {
            glm::vec3 color;
            float low, high, width;
        };
        static constexpr Spike SPIKES[3] = {{{0.33f, 0.24f, 0.56f}, 0.24f, 0.12f, 0.050f},
                                            {{0.38f, 0.17f, 0.31f}, 0.42f, 0.06f, 0.095f},
                                            {{0.88f, 0.87f, 0.83f}, 0.09f, 0.17f, 0.105f}};
        const bool spiked = variant >= 12;
        const uint32_t BLADES = flowering || spiked ? 3 : 5;

        // the flowers come after all stems: grass.vert tells them by the number of the vertex
        struct Stem {
            glm::vec3 mid, top, out, side;
        };
        std::vector<Stem> stems;
        for (uint32_t b = 0; b < BLADES; ++b) {
            const float yaw = (static_cast<float>(b) + rng.uniform(-0.35f, 0.35f)) * 6.2831853f / BLADES;
            const glm::vec3 out = {std::cos(yaw), 0, std::sin(yaw)};
            const glm::vec3 side = glm::normalize(glm::cross(out, glm::vec3(0, 1, 0)) + out * rng.uniform(-0.4f, 0.4f));
            const glm::vec3 root = out * rng.uniform(0.0f, 0.10f);
            const float height = rng.uniform(st.height.x, st.height.y);
            const float lean = rng.uniform(st.lean.x, st.lean.y); // outward reach of the tip (fraction of height)
            const float width = rng.uniform(st.width.x, st.width.y); // half width at unit height
            // bend: mid at midHeight leans ~0.4 as much as the tip; ferns arc over (tip lower than mid)
            const glm::vec3 mid = root + glm::vec3(0, st.midHeight * height, 0) + out * (lean * height * 0.42f);
            const glm::vec3 top = root + glm::vec3(0, st.topHeight * height, 0) + out * (lean * height);
            const glm::vec3 face = glm::normalize(glm::cross(side, top - root));
            const glm::vec3 n = glm::normalize(glm::vec3(0, 1, 0) * 0.7f + face * 0.5f); // mostly up: soft field lighting
            const glm::vec3 midColor = glm::mix(st.base, st.tip, 0.6f);
            // grass.vert turns the card data into the place on the blade: corner = root / middle, left / right,
            // variant bit 0: the tip, bit 1: fern (grass_depth.frag cuts the leaflets out)
            const uint32_t kind = variant == 7 ? 2 : 0;
            const uint32_t v0 = mb.leafVertex(root - side * width * st.baseWidth, n, st.base, 0, kind);
            const uint32_t v1 = mb.leafVertex(root + side * width * st.baseWidth, n, st.base, 1, kind);
            const uint32_t v2 = mb.leafVertex(mid + side * width * st.midWidth, n, midColor, 3, kind);
            const uint32_t v3 = mb.leafVertex(mid - side * width * st.midWidth, n, midColor, 2, kind);
            const uint32_t v4 = mb.leafVertex(top, n, st.tip, 0, kind | 1);
            mb.triangle(v0, v1, v2);
            mb.triangle(v0, v2, v3);
            mb.triangle(v3, v2, v4);
            stems.push_back({mid, top, out, side});
        }
        for (const Stem &stem: stems) {
            if (spiked) {
                // two crossed triangles around the end of the stem
                const Spike &spike = SPIKES[variant - 12];
                const glm::vec3 petals = spike.color * rng.uniform(0.8f, 1.2f);
                const glm::vec3 axis = glm::normalize(stem.top - stem.mid);
                const glm::vec3 low = stem.top - axis * spike.low, high = stem.top + axis * spike.high;
                const glm::vec3 spikeNormal = glm::normalize(glm::vec3(0, 0.7f, 0) + stem.out * 0.3f);
                for (const glm::vec3 across: {stem.side, glm::normalize(glm::cross(stem.side, axis))}) {
                    mb.triangle(mb.vertex(low - across * spike.width, spikeNormal, petals * 0.75f, VegetationMaterial::FLESH),
                                mb.vertex(low + across * spike.width, spikeNormal, petals * 0.75f, VegetationMaterial::FLESH),
                                mb.vertex(high, spikeNormal, petals * 1.15f, VegetationMaterial::FLESH));
                }
            }
            if (flowering) {
                // a square that looks up and a little outward, turned about its axis at random
                const Head &head = HEADS[variant - 8];
                const glm::vec3 petals = head.color * rng.uniform(0.88f, 1.05f);
                const glm::vec3 up = glm::normalize(glm::vec3(0, 1, 0) + stem.out * rng.uniform(0.1f, 0.8f) + stem.side * rng.uniform(-0.3f, 0.3f));
                const float turn = rng.uniform(0.0f, 6.2831853f), radius = rng.uniform(head.radius.x, head.radius.y);
                const glm::vec3 a = anyPerpendicular(up), b = glm::cross(up, a);
                const glm::vec3 x = (a * std::cos(turn) + b * std::sin(turn)) * radius;
                const glm::vec3 y = (b * std::cos(turn) - a * std::sin(turn)) * radius;
                const glm::vec3 centre = stem.top + up * 0.005f;
                const uint32_t v0 = mb.vertex(centre - x - y, up, petals, VegetationMaterial::FLESH);
                const uint32_t v1 = mb.vertex(centre + x - y, up, petals, VegetationMaterial::FLESH);
                const uint32_t v2 = mb.vertex(centre + x + y, up, petals, VegetationMaterial::FLESH);
                const uint32_t v3 = mb.vertex(centre - x + y, up, petals, VegetationMaterial::FLESH);
                mb.triangle(v0, v1, v2);
                mb.triangle(v0, v2, v3);
            }
        }
        return std::move(mb.mesh);
    }

    uint32_t twigSpecies(const LeafShape shape) {
        static const auto indices = [] {
            std::array<uint32_t, static_cast<size_t>(LeafShape::COUNT)> found = {};
            const auto &all = defaultSpecies();
            for (size_t i = 0; i < all.size(); ++i) if (all[i].archetype == TreeArchetype::TWIG) found[static_cast<size_t>(all[i].leafShape)] = static_cast<uint32_t>(i);
            return found;
        }();
        return indices[static_cast<size_t>(shape)];
    }

    uint32_t partSpecies(const TrunkPart part) {
        static const auto indices = [] {
            std::array<uint32_t, static_cast<size_t>(TrunkPart::COUNT)> found = {};
            const auto &all = defaultSpecies();
            for (size_t i = 0; i < all.size(); ++i) if (all[i].archetype == TreeArchetype::TRUNK_PART) found[static_cast<size_t>(all[i].trunkPart)] = static_cast<uint32_t>(i);
            return found;
        }();
        return indices[static_cast<size_t>(part)];
    }

    bool opensTwigs(const TreeSpecies &species) {
        // blossoms have cards of their own (MAT_BLOSSOMS)
        const bool blossom = species.leafColor.b > species.leafColor.g;
        return species.archetype == TreeArchetype::SPACE_COLONIZATION && species.leafShape != LeafShape::NEEDLES && !species.leafless && !blossom;
    }

    uint32_t caveSpecies(const CaveSpecies species) {
        static const auto indices = [] {
            constexpr std::array<const char *, static_cast<size_t>(CaveSpecies::COUNT)> NAMES = {
                    "종유석", "석순", "석주", "고드름", "얼음 석순", "얼음 기둥", "수정", "매달린 수정", "현무암 주상절리", "거대 버섯 (동굴)", "동굴 바위", "벽 수정",
                    "갱도 버팀목", "부러진 버팀목", "갱도 레일", "사갱 레일", "광차"};
            std::array<uint32_t, NAMES.size()> found = {};
            const auto &all = defaultSpecies();
            for (size_t i = 0; i < NAMES.size(); ++i) {
                found[i] = static_cast<uint32_t>(std::ranges::find(all, std::string(NAMES[i]), &TreeSpecies::name) - all.begin());
            }
            return found;
        }();
        return indices[static_cast<size_t>(species)];
    }

    float speciesFitness(const TreeSpecies &species, const float temperature, const float humidity) {
        const auto ramp = [](const float v, const glm::vec3 r) {
            if (v <= r.x || v >= r.z) return 0.0f;
            return v < r.y ? (v - r.x) / std::max(r.y - r.x, 1e-3f) : (r.z - v) / std::max(r.z - r.y, 1e-3f);
        };
        if (species.cave || species.structure) return 0.0f;
        return ramp(temperature, species.temperature) * ramp(humidity, species.humidity) * species.abundance;
    }

    namespace {
        /** VegetationMesh::flexibility of a trunk (m): a thin one bends far, with the square of height / diameter. */
        float trunkFlexibility(const float height, const float radius) {
            constexpr float USUAL = 45.0f;
            const float slender = height / (2.0f * std::max(radius, 1e-3f)) / USUAL;
            return slender * slender;
        }

        /** The branches of a tree, the same for every LOD. */
        Skeleton growSkeleton(const TreeSpecies &species, Rng &rng, const float height) {
            Skeleton sk = species.archetype == TreeArchetype::CONIFER ? conifer(species, rng, height) : spaceColonization(species, rng, height);
            sk.computeRadii(species.tipRadius, species.pipeExponent);
            if (species.stems == 1) sk.thickenTrunk(height / (2.0f * species.slenderness), species.leafRadiusLimit);

            breakLimb(sk, species, rng, height);

            return sk;
        }

        // wide trunks on a slope: the downhill side of the roots must reach the ground (plants stand on slopes up to 0.75)
        void sinkRoot(Skeleton &sk) { sk.nodes[0].position.y -= 1.5f * sk.nodes[0].radius; }

        /** The foot of the trunk in the frame that buildWood gives it. */
        RootPlate rootPlate(const Skeleton &sk) {
            const Node &root = sk.nodes[0];
            const Node &next = sk.nodes[*std::ranges::max_element(root.children, {}, [&sk](const int32_t c) { return sk.nodes[c].radius; })];
            const glm::vec3 dir = glm::normalize(next.position - root.position), side = anyPerpendicular(dir);
            return {{next.radius, 40.0f * next.radius, true}, side, glm::cross(dir, side)};
        }
    } // namespace

    VegetationMesh generateRoots(const TreeSpecies &species, const uint32_t worldSeed, const uint32_t speciesIndex, const uint32_t variant, const uint32_t lod) {
        MeshBuilder mb;
        mb.mesh.castsShadow = false;
        mb.mesh.flexibility = 0.0f;
        const bool branching = species.archetype == TreeArchetype::SPACE_COLONIZATION || species.archetype == TreeArchetype::CONIFER;
        if (branching && species.stems == 1) {
            // the same draws as in generateTree
            Rng rng(seedOf(worldSeed, speciesIndex, variant));
            const float height = rng.uniform(species.height.x, species.height.y);
            Skeleton sk = growSkeleton(species, rng, height);

            // thin trunks hold on below the ground
            constexpr float THICK = 0.18f;
            if (sk.nodes[0].radius >= THICK && !sk.nodes[0].children.empty()) {
                sinkRoot(sk);
                Rng own(seedOf(worldSeed, speciesIndex + 0x5000u, variant));
                buildRoots(mb, rootPlate(sk), species, own, lod);
            }
        }
        return std::move(mb.mesh);
    }

    FallenTrunk fallenTrunk(const TreeSpecies &species, const uint32_t worldSeed, const uint32_t speciesIndex, const uint32_t variant) {
        Rng rng(seedOf(worldSeed, speciesIndex, variant));
        const float length = rng.uniform(species.height.x, species.height.y);
        return drawTrunk(rng, length);
    }

    VegetationMesh generateTree(const TreeSpecies &species, const uint32_t worldSeed, const uint32_t speciesIndex,
                                const uint32_t variant, const uint32_t lod) {
        Rng rng(seedOf(worldSeed, speciesIndex, variant));
        const float height = rng.uniform(species.height.x, species.height.y);
        MeshBuilder mb;

        // what is not a tree has few triangles anyway: no middle step
        const uint32_t step = lod < 2 ? lod : lod - 1;
        switch (species.archetype) {
            case TreeArchetype::SPACE_COLONIZATION:
            case TreeArchetype::CONIFER: {
                Skeleton sk = growSkeleton(species, rng, height);
                if (species.stems == 1) {
                    mb.mesh.flexibility = trunkFlexibility(height, sk.nodes[0].radius);
                    sinkRoot(sk);
                }
                buildWood(mb, sk, species, rng, lod);
                buildLeaves(mb, sk, species, rng, species.archetype == TreeArchetype::CONIFER, lod);
                if (lod == 0) describeTrunk(mb.mesh.form, sk, species);
                break;
            }
            case TreeArchetype::PALM:
                buildPalm(mb, species, rng, height, lod);

                // fibres instead of wood: supple for its thickness
                mb.mesh.flexibility = 2.5f * trunkFlexibility(height, species.trunkRadius);
                break;
            case TreeArchetype::MUSHROOM:
                buildMushroom(mb, species, rng, height);
                if (step > 0) decimate(mb.mesh, step == 1 ? 0.3f : 0.9f);
                break;
            case TreeArchetype::CACTUS:
                buildCactus(mb, species, rng, height, step);
                mb.mesh.flexibility = 0.05f;
                break;
            case TreeArchetype::ROCK: buildRock(mb, species, rng, height, step); break;
            case TreeArchetype::HEWN_STONE: buildHewnStone(mb, species, rng, height, step); break;
            case TreeArchetype::LOG:
                buildLog(mb, species, rng, height, step);
                mb.mesh.flexibility = 0.0f;
                break;
            case TreeArchetype::DRIPSTONE: buildDripstone(mb, species, rng, step); break;
            case TreeArchetype::PRISMS:
                if (species.kind == InstanceKind::CRYSTAL) buildCrystals(mb, species, rng);
                else buildBasalt(mb, species, rng, step);
                break;
            case TreeArchetype::MINE_WORK:
                buildMineWork(mb, species, rng, step);
                mb.mesh.flexibility = 0.0f;
                break;
            case TreeArchetype::BAMBOO:
                buildBamboo(mb, species, rng, height, lod);
                mb.mesh.flexibility = 1.8f;
                break;

            case TreeArchetype::MOUND: buildMound(mb, species, rng, step); break;
            case TreeArchetype::MUD_PLATES: buildMudPlates(mb, species, rng, step); break;

            case TreeArchetype::TWIG:
                mb.mesh = generateTwig(species.leafShape, seedOf(worldSeed, static_cast<uint32_t>(species.leafShape), 400u + variant), lod);
                break;
            case TreeArchetype::TRUNK_PART:
                if (lod < 3) mb.mesh = generatePart(species.trunkPart, variant, seedOf(worldSeed, static_cast<uint32_t>(species.trunkPart), 500u + variant), lod);
                break;

            case TreeArchetype::BURROW: buildBurrow(mb, rng, species.barkColor, variant, step); break;
            case TreeArchetype::NEST: buildNest(mb, rng, species.barkColor); break;

            // the meshes of the archetypes above
            default: break;
        }

        // positions of plants lie 0.25 m below the ground
        mb.mesh.form.foot = footRadius(mb.mesh, 0.25f);
        if (species.kind == InstanceKind::GROUND) {
            mb.mesh.flexibility = 0.0f;
            mb.mesh.castsShadow = species.archetype == TreeArchetype::BURROW;
        }

        // corals: no wind down there
        if (species.seaFloor) mb.mesh.flexibility = 0.0f;
        return std::move(mb.mesh);
    }

    VegetationMesh generateSnow(const TreeSpecies &species, const uint32_t worldSeed, const uint32_t speciesIndex, const uint32_t variant) {
        // the same first draw and the same branches as in generateTree
        Rng rng(seedOf(worldSeed, speciesIndex, variant));
        const float height = rng.uniform(species.height.x, species.height.y);
        MeshBuilder mb;
        SnowBuilder snow(mb, rng);
        switch (species.archetype) {
            case TreeArchetype::CONIFER:
                snow.addBoughs(growSkeleton(species, rng, height), mb.mesh.boughs);
                break;
            case TreeArchetype::SPACE_COLONIZATION:
                snow.addBranches(growSkeleton(species, rng, height), 0.015f);
                break;
            case TreeArchetype::ROCK:
            case TreeArchetype::HEWN_STONE:
            case TreeArchetype::LOG:
                if (species.cave || species.afloat || species.seaFloor) break;
                snow.addTops(generateTree(species, worldSeed, speciesIndex, variant), std::min(0.10f, 0.22f * height));
                break;
            default: break;
        }
        mb.mesh.castsShadow = false;
        return std::move(mb.mesh);
    }
} // namespace merutilm::biome
