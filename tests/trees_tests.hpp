//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Tests of leaves, twigs and what grows on trees. Included by placement_tests.cpp (check).

#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <random>
#include <set>
#include <vector>
#include "vegetation/LeafTwig.hpp"
#include "vegetation/NearCards.hpp"
#include "vegetation/TreeGenerator.hpp"
#include "vegetation/TrunkParts.hpp"
#include "vegetation/TwigMesh.hpp"

namespace {
    using merutilm::biome::LeafShape;
    using merutilm::biome::TreePart;
    using merutilm::biome::TrunkPart;

    /** Largest share of the points of the leaves of any shape that no triangle of its twig lies above or below. */
    float largestUncovered() {
        using namespace merutilm::biome;
        float worst = 0;
        for (uint32_t i = 0; i < static_cast<uint32_t>(LeafShape::COUNT); ++i) {
            const auto shape = static_cast<LeafShape>(i);
            if (shape == LeafShape::NEEDLES) continue;
            for (uint32_t lod = 0; lod < 2; ++lod) {
                const VegetationMesh twig = generateTwig(shape, 7, lod);
                const auto covered = [&](const glm::vec2 at) {
                    for (size_t t = 0; t + 2 < twig.indices.size(); t += 3) {
                        std::array<glm::vec2, 3> p = {};
                        for (uint32_t k = 0; k < 3; ++k) p[k] = glm::vec2(twig.vertices[twig.indices[t + k]].position);
                        std::array<float, 3> side = {};
                        for (uint32_t k = 0; k < 3; ++k) {
                            const glm::vec2 edge = p[(k + 1) % 3] - p[k], way = at - p[k];
                            side[k] = edge.x * way.y - edge.y * way.x;
                        }
                        const auto [low, high] = std::ranges::minmax(side);
                        if (high - low > 1e-9f && (low >= -1e-7f || high <= 1e-7f)) return true;
                    }
                    return false;
                };
                uint32_t points = 0, bare = 0;
                for (const TwigLeaf &leaf: twigLayout(shape).leaves) {
                    const glm::vec2 along = {std::cos(leaf.angle), std::sin(leaf.angle)}, across = {-along.y, along.x};
                    for (uint32_t k = 0; k < 144; ++k) {
                        const float s = (static_cast<float>(k / 12) + 0.5f) / 12.0f, t = leafHalfWidth(shape) * ((static_cast<float>(k % 12) + 0.5f) / 6.0f - 1.0f);
                        if (leafSample(shape, leaf.cell, s, t).coverage < 0.5f) continue;
                        ++points;
                        bare += covered(leaf.base + leaf.length * (s * along + t * across)) ? 0 : 1;
                    }
                }
                worst = std::max(worst, static_cast<float>(bare) / static_cast<float>(points));
            }
        }
        return worst;
    }

    /** The leaves lie on their card, and shadow rays meet the area and the middle of what is drawn. */
    void testLeafTwigs() {
        using namespace merutilm::biome;
        bool inside = true;
        float worst = 0;
        for (uint32_t i = 0; i < static_cast<uint32_t>(LeafShape::COUNT); ++i) {
            const auto shape = static_cast<LeafShape>(i);

            // needles stay as they were
            if (shape == LeafShape::NEEDLES) continue;
            for (const TwigLeaf &leaf: twigLayout(shape).leaves) {
                for (uint32_t k = 0; k <= 20; ++k) {
                    for (const float side: {-1.0f, 1.0f}) {
                        const float s = static_cast<float>(k) / 20.0f, t = side * leafHalfWidth(shape);
                        if (leafSample(shape, leaf.cell, s, 0.9f * t).coverage < 0.5f) continue;
                        const glm::vec2 along = {std::cos(leaf.angle), std::sin(leaf.angle)}, across = {-along.y, along.x};
                        const glm::vec2 at = leaf.base + leaf.length * (s * along + t * across);
                        inside = inside && std::min(at.x, at.y) > -0.002f && std::max(at.x, at.y) < 1.002f;
                    }
                }
            }
            float coverage = 0;
            const LeafOutline found = leafOutline(shape, coverage), &used = LEAF_OUTLINES[i];
            worst = std::max({worst, glm::length(found.centre - used.centre), glm::length(found.extent - used.extent)});
            check(std::abs(2.0f * used.extent.x * used.extent.y - coverage) < 0.02f, "a shadow ray meets as much of a card as the eye");

            // the hull of a leaf may look over the edge a little
            for (uint32_t lod = 0; lod < 2; ++lod) {
                const VegetationMesh twig = generateTwig(shape, 7, lod);
                for (const VegetationVertex &v: twig.vertices) inside = inside && std::min(v.position.x, v.position.y) > -0.06f && std::max(v.position.x, v.position.y) < 1.06f;
            }
        }

        // seen from above, the opened leaves cover the ones of the card
        const float bare = largestUncovered();
        std::printf("       points of leaves that an opened twig leaves out: at most %.2f %%\n", 100.0f * bare);
        check(bare < 0.03f, "an opened twig has all the leaves of its card");
        std::printf("       greatest difference to LEAF_OUTLINES %.4f\n", worst);
        check(worst < 0.01f, "the outlines for the shadow rays are the ones of the cards");
        check(inside, "every leaf lies on its card");
    }

    /** The cells find the same cards as looking at each of them. */
    void testNearCards() {
        using namespace merutilm::biome;
        std::mt19937 random(5);
        const auto &all = defaultSpecies();
        uint32_t wrong = 0, broken = 0;
        size_t most = 0;
        for (uint32_t i = 0; i < all.size(); ++i) {
            if (!opensTwigs(all[i])) continue;
            const VegetationMesh mesh = generateTree(all[i], 1337, i, 1, 0);
            const NearCards cards(mesh);
            for (const NearCards::Card &card: cards.all()) {
                for (uint32_t k = 0; k < 4; ++k) broken += (mesh.vertices[card.first + k].packed >> 26 & 3u) != k ? 1 : 0;
            }
            std::uniform_real_distribution<float> aside(-mesh.radius, mesh.radius), up(0.0f, mesh.height);
            for (uint32_t k = 0; k < 40; ++k) {
                const glm::vec3 eye = {aside(random), up(random), aside(random)};
                std::vector<NearCards::Near> near;
                cards.within(eye, 4.0f, near);
                std::set<uint32_t> found;
                for (const NearCards::Near &n: near) found.insert(n.card.first);
                size_t expected = 0;
                for (const NearCards::Card &card: cards.all()) {
                    if (glm::distance(eye, card.centre) >= 4.0f * card.length) continue;
                    ++expected;
                    wrong += found.contains(card.first) ? 0 : 1;
                }
                wrong += expected == near.size() ? 0 : 1;
                most = std::max(most, near.size());
            }
        }
        std::printf("       up to %zu cards within reach\n", most);
        check(wrong == 0, "the cells return exactly the near cards");
        check(broken == 0, "the corners of a card follow each other");
    }

    /** What grows on trees: on the bark, as often as it should, and not in dry or cold places. */
    void testTreeParts() {
        using namespace merutilm::biome;
        constexpr uint32_t TREES = 4000;
        struct Place {
            const char *name;
            float damp, temperature;
        };
        const auto &all = defaultSpecies();
        for (const auto &[tree, place]: {std::pair{"참나무", Place{"temperate", 0.8f, 13.0f}}, std::pair{"참나무", Place{"rainforest", 1.0f, 26.0f}},
                                         std::pair{"참나무", Place{"dry", 0.0f, 25.0f}}, std::pair{"고사목", Place{"temperate", 0.8f, 13.0f}}}) {
            const auto species = std::ranges::find(all, std::string(tree), &TreeSpecies::name);
            check(species != all.end(), "the species exists");
            if (species == all.end()) return;
            const VegetationMesh mesh = generateTree(*species, 1337, static_cast<uint32_t>(species - all.begin()), 0, 0);
            std::array<uint32_t, static_cast<size_t>(TrunkPart::COUNT)> with = {};
            float off = 0;
            bool same = true, differ = false;
            size_t most = 0, last = 0;
            for (uint32_t k = 0; k < TREES; ++k) {
                const uint32_t seed = k * 2654435769u;
                const std::vector<TreePart> parts = partsOf(*species, mesh.form, seed, place.damp, place.temperature);
                const std::vector<TreePart> again = partsOf(*species, mesh.form, seed, place.damp, place.temperature);
                same = same && parts.size() == again.size() && (parts.empty() || parts.back().local == again.back().local);
                differ = differ || parts.size() != last;
                last = parts.size();
                most = std::max(most, parts.size());
                std::array<bool, static_cast<size_t>(TrunkPart::COUNT)> has = {};
                for (const TreePart &part: parts) {
                    has[static_cast<size_t>(part.part)] = true;
                    if (part.part != TrunkPart::STUB && part.part != TrunkPart::BRACKETS) continue;
                    const TrunkForm::Point there = mesh.form.surface(part.local.y, part.angle);
                    off = std::max(off, std::abs(glm::length(glm::vec2(part.local.x - there.at.x, part.local.z - there.at.z)) - there.radius));
                }
                for (size_t p = 0; p < has.size(); ++p) with[p] += has[p] ? 1 : 0;
            }
            const auto share = [&with](const TrunkPart part) { return static_cast<float>(with[static_cast<size_t>(part)]) / TREES; };
            std::printf("       %s, %s: stubs %.2f knots %.2f brackets %.3f climbers %.2f lianas %.2f of the trees, at most %zu parts\n", tree, place.name, share(TrunkPart::STUB),
                        share(TrunkPart::KNOT), share(TrunkPart::BRACKETS), share(TrunkPart::CLIMBER), share(TrunkPart::LIANA), most);
            check(same && differ, "a tree keeps its parts, its neighbour has others");
            check(off < 0.02f, "rigid parts stand on the bark");
            if (!species->leafless) check(share(TrunkPart::BRACKETS) <= 1.0f / 12.0f, "few living trees have fungi");
            if (place.damp == 0.0f) check(share(TrunkPart::BRACKETS) + share(TrunkPart::CLIMBER) + share(TrunkPart::LIANA) == 0.0f, "nothing grows on trees in dry places");
            if (place.temperature < 18.0f) check(share(TrunkPart::LIANA) == 0.0f, "lianas need warmth");
        }

        // the form that parts stand on is the drawn trunk
        float worst = 0;
        for (const char *name: {"참나무", "단풍나무", "은행나무", "자작나무", "소나무"}) {
            const auto species = std::ranges::find(all, std::string(name), &TreeSpecies::name);
            if (species == all.end()) continue;
            const VegetationMesh mesh = generateTree(*species, 1337, static_cast<uint32_t>(species - all.begin()), 2, 0);
            check(mesh.form.trunk.size() > 1, "the trunk is described");
            for (const VegetationVertex &v: mesh.vertices) {
                const TrunkForm::Point axis = mesh.form.surface(v.position.y, 0.0f);
                const glm::vec2 way = {v.position.x - axis.at.x, v.position.z - axis.at.z};
                const float radius = mesh.form.surface(v.position.y, std::atan2(way.x, way.y)).radius;

                // only the trunk itself: limbs reach away from it
                if (v.packed >> 30 != 0u || v.position.y < 0.5f || v.position.y > std::min(mesh.form.clear, 2.5f) || glm::length(way) > 1.6f * radius) continue;
                worst = std::max(worst, std::abs(glm::length(way) - radius));
            }
        }
        std::printf("       greatest distance of the drawn bark from the described one %.3f m\n", worst);
        check(worst < 0.05f, "the described trunk is the drawn one");
    }

    /** About every second broadleaf tree has lost a limb, no two at the same height. */
    void testBrokenLimbs() {
        using namespace merutilm::biome;
        const auto &all = defaultSpecies();
        uint32_t trees = 0, leafy = 0;
        size_t before = 0;
        for (uint32_t i = 0; i < all.size(); ++i) {
            if (all[i].archetype != TreeArchetype::SPACE_COLONIZATION || all[i].stems != 1 || all[i].seaFloor) continue;
            for (uint32_t variant = 0; variant < 4; ++variant) {
                const VegetationMesh mesh = generateTree(all[i], 1337, i, variant, 1);
                ++trees;
                leafy += !all[i].leafless && std::ranges::any_of(mesh.vertices, [](const VegetationVertex &v) { return v.packed >> 30 == 1u; }) ? 1 : 0;
                before += mesh.indices.size() / 3;
                for (const VegetationVertex &v: mesh.vertices) {
                    if (!std::isfinite(v.position.x + v.position.y + v.position.z)) {
                        check(false, "a broken limb leaves a whole tree");
                        return;
                    }
                }
            }
        }
        std::printf("       %u trees, %u with leaves, %zu triangles in LOD 1\n", trees, leafy, before);
        check(leafy * 10 > trees * 7, "the crowns are still there");
    }

    /** Every leaf of a tree in flower is drawn as a blossom: leafBlue in vegetation_common.glsl tells it by red and green. */
    void testBlossoms() {
        using namespace merutilm::biome;
        const std::vector<TreeSpecies> &species = defaultSpecies();
        uint32_t kinds = 0, petals = 0, green = 0;
        for (uint32_t k = 0; k < species.size(); ++k) {
            if (species[k].archetype != TreeArchetype::SPACE_COLONIZATION || species[k].leafColor.b <= species[k].leafColor.g) continue;
            ++kinds;
            for (uint32_t lod = 0; lod < 3; ++lod) {
                for (const VegetationVertex &v: generateTree(species[k], 1337, k, 0, lod).vertices) {
                    if (v.packed >> 30 != static_cast<uint32_t>(VegetationMaterial::LEAF)) continue;
                    const float ratio = static_cast<float>(v.packed >> 16 & 31u) / static_cast<float>(v.packed >> 21 & 31u);
                    ++(ratio >= 1.25f && ratio <= 1.45f ? petals : green);
                }
            }
        }
        std::printf("       %u corners of petals in %u kinds\n", petals, kinds);
        check(kinds > 0 && petals > 0 && green == 0, "trees in flower have no green cards");
    }

    /** Every mesh of the library fits into its buffers at the same time. */
    void testPoolSize() {
        using namespace merutilm::biome;
        const auto &all = defaultSpecies();
        size_t vertices = 0, indices = 0, own = 0;
        for (uint32_t i = 0; i < all.size(); ++i) {
            for (uint32_t k = 0; k < 4 * TREE_LODS; ++k) {
                const VegetationMesh mesh = generateTree(all[i], 1337, i, k % 4, k / 4);
                vertices += mesh.vertices.size();
                indices += mesh.indices.size();
                if (all[i].archetype == TreeArchetype::TWIG || all[i].archetype == TreeArchetype::TRUNK_PART) own += mesh.vertices.size();
            }
        }
        const double share = static_cast<double>(vertices) / POOL_VERTICES, indexShare = static_cast<double>(indices) / POOL_INDICES;
        std::printf("       %zu vertices (%.1f %%), %.1f %% of the indices; twigs and parts %zu\n", vertices, 100.0 * share, 100.0 * indexShare, own);
        check(share < 0.96 && indexShare < 0.96, "all meshes fit into the pool");
    }
} // namespace
