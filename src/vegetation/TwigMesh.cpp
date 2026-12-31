//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "TwigMesh.hpp"
#include "MeshBuilder.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace merutilm::biome {
    using namespace mesh;

    namespace {
        /** Half widths of a leaf that hold its outline: at the foot, at two rows between and at the tip, in lengths of the leaf. */
        struct Hull {
            std::array<float, 4> along;
            std::array<float, 4> half;
            float area;
        };

        /** Largest distance from the middle line of any leaf of the shape, in rows from the foot to the tip. */
        std::vector<float> outlineOf(const LeafShape shape) {
            constexpr uint32_t ROWS = 96, STEPS = 96;
            std::vector<float> widest(ROWS, 0.0f);
            const float reach = leafHalfWidth(shape);
            for (uint32_t cell = 0; cell < static_cast<uint32_t>(LeafCell::COUNT); ++cell) {
                for (uint32_t y = 0; y < ROWS; ++y) {
                    for (uint32_t x = 0; x < STEPS; ++x) {
                        const float t = reach * (2.0f * (static_cast<float>(x) + 0.5f) / STEPS - 1.0f);
                        if (leafSample(shape, static_cast<LeafCell>(cell), (static_cast<float>(y) + 0.5f) / ROWS, t).coverage > 0.4f) widest[y] = std::max(widest[y], std::abs(t));
                    }
                }
            }
            return widest;
        }

        /** The smallest hull with a given foot, tip and rows that no leaf looks out of. */
        Hull hullWith(const std::vector<float> &widest, const float foot, const float tip, const float first, const float second) {
            Hull hull = {.along = {0.0f, first, second, 1.0f}, .half = {foot, 0.0f, 0.0f, tip}, .area = 0.0f};
            const auto rows = static_cast<float>(widest.size());

            // a little more: the uv are rounded
            constexpr float MARGIN = 0.012f;
            for (uint32_t pass = 0; pass < 2; ++pass) {
                for (size_t y = 0; y < widest.size(); ++y) {
                    if (widest[y] <= 0.0f) continue;
                    const float s = (static_cast<float>(y) + 0.5f) / rows, need = widest[y] + MARGIN;
                    if (s < first) {
                        hull.half[1] = std::max(hull.half[1], foot + (need - foot) * first / s);
                    } else if (s > second) {
                        hull.half[2] = std::max(hull.half[2], tip + (need - tip) * (1.0f - second) / (1.0f - s));
                    } else {
                        const float t = (s - first) / (second - first);
                        const float lack = std::max(need - std::lerp(hull.half[1], hull.half[2], t), 0.0f);
                        hull.half[1] += lack;
                        hull.half[2] += lack;
                    }
                }
            }
            for (uint32_t k = 0; k < 3; ++k) hull.area += (hull.half[k] + hull.half[k + 1]) * (hull.along[k + 1] - hull.along[k]);
            return hull;
        }

        Hull hullOf(const LeafShape shape) {
            const std::vector<float> widest = outlineOf(shape);

            // the hull stays inside of its cell of the atlas
            const float most = 0.5f * leafAtlasScale(shape) - 0.005f;
            Hull best = {.along = {}, .half = {}, .area = 1e9f};
            for (const float foot: {0.0f, 0.08f, 0.2f, 0.3f, 0.4f}) {
                for (uint32_t t = 0; t < 7; ++t) {
                    for (const float first: {0.14f, 0.22f, 0.30f, 0.38f, 0.45f}) {
                        for (const float second: {0.55f, 0.63f, 0.71f, 0.80f, 0.88f}) {
                            const Hull hull = hullWith(widest, foot, 0.08f * static_cast<float>(t), first, second);
                            if (hull.area < best.area && std::ranges::max(hull.half) < most) best = hull;
                        }
                    }
                }
            }
            if (best.area > 1e8f) throw std::logic_error("no hull of the leaf fits into its cell of the atlas");
            return best;
        }

        /** Four corners around the leaf for LOD 1: a kite, or a quad where the leaf is broad at its tip. */
        struct Corners {
            // s and t of the corners, counter-clockwise from the foot
            std::array<glm::vec2, 4> at;
        };

        Corners cornersOf(const Hull &hull, const LeafShape shape) {
            const float most = 0.5f * leafAtlasScale(shape) - 0.005f;
            float side = 0, middle = 0.4f, least = 1e9f;
            for (const float s: {0.25f, 0.3f, 0.35f, 0.4f, 0.45f, 0.5f, 0.55f, 0.6f}) {
                float half = 0;
                for (uint32_t k = 1; k < 3; ++k) half = std::max(half, hull.half[k] * (hull.along[k] < s ? s / hull.along[k] : (1.0f - s) / (1.0f - hull.along[k])));
                if (half < least) {
                    least = half;
                    side = half;
                    middle = s;
                }
            }
            if (side < most && hull.half[3] == 0.0f && hull.half[0] == 0.0f) return {{glm::vec2(0, 0), glm::vec2(middle, -side), glm::vec2(1, 0), glm::vec2(middle, side)}};
            const float widest = std::ranges::max(hull.half);
            const float foot = std::max(hull.half[0], (hull.half[1] - hull.along[1] * widest) / (1.0f - hull.along[1]));
            return {{glm::vec2(0, -foot), glm::vec2(1, -widest), glm::vec2(1, widest), glm::vec2(0, foot)}};
        }

        // how far the halves of a leaf are folded up and its tip hangs down
        constexpr float FOLD = 0.21f;
        constexpr float DROOP = 0.15f;

        /** Where a leaf stands above the card. */
        struct Stand {
            float foot;

            // rise per length along and across the leaf
            float pitch, roll;
        };

        struct TwigBuilder {
            MeshBuilder mb = {};
            LeafShape shape;

            uint32_t vertex(const glm::vec2 place, const TwigHeights heights, const uint32_t atlas, const glm::vec2 tone, const glm::vec2 lean, const VegetationMaterial material) {
                const float turn = std::atan2(lean.y, lean.x) / (2.0f * PI) * 16.0f;
                const uint32_t direction = static_cast<uint32_t>(static_cast<int32_t>(std::lround(turn)) & 15);
                const glm::uvec2 levels = glm::uvec2(glm::round(glm::clamp(tone * 0.5f, 0.0f, 1.0f) * TWIG_TONE_STEPS));
                mb.mesh.vertices.push_back({glm::vec3(place, heights.pack()),
                                            atlas | levels.x << 16 | levels.y << 21 | direction << 26 | static_cast<uint32_t>(material) << 30});
                return static_cast<uint32_t>(mb.mesh.vertices.size() - 1);
            }

            /** A vertex of a leaf at s along it and t across. */
            uint32_t leafVertex(const TwigLeaf &leaf, const Stand &stand, const uint32_t rank, const float s, const float t) {
                const glm::vec2 uv = leafAtlasUv(shape, leaf.cell, s, t);
                const glm::uvec2 texel = glm::uvec2(glm::clamp(glm::round(uv * 256.0f), 0.0f, 255.0f));

                // back from the rounded uv: the picture of the leaf stays where the card has it
                const glm::vec2 foot = leafAtlasUv(shape, leaf.cell, 0.0f, 0.0f);
                const float scale = leafAtlasScale(shape) * static_cast<float>(ATLAS_CELLS);
                const glm::vec2 own = (glm::vec2(texel) / 256.0f - foot) * scale;
                const glm::vec2 along = {std::cos(leaf.angle), std::sin(leaf.angle)}, across = {-along.y, along.x};
                const glm::vec2 place = leaf.base + leaf.length * (along * own.y + across * own.x);
                const float half = own.x > 0.02f ? 1.0f : own.x < -0.02f ? -1.0f : 0.0f;
                const float lift = stand.foot + leaf.length * ((stand.pitch - DROOP) * own.y + stand.roll * own.x + FOLD * std::abs(own.x));
                const float bend = leaf.length * DROOP * std::max(own.y - own.y * own.y, 0.0f);

                // it leans to where it falls off
                const glm::vec2 lean = -(along * (stand.pitch - DROOP * 2.0f * own.y) + across * (stand.roll + 1.6f * FOLD * half));
                return vertex(place, {lift, bend, rank}, texel.x | texel.y << 8, leaf.tone, lean, VegetationMaterial::LEAF);
            }
        };
    } // namespace

    float TwigHeights::pack() const {
        const auto lifted = static_cast<uint32_t>(std::lround(std::clamp((lift / LIFT + 1.0f) * 0.5f, 0.0f, 1.0f) * LIFT_STEPS));
        const auto bent = static_cast<uint32_t>(std::lround(std::clamp(bend / BEND, 0.0f, 1.0f) * BEND_STEPS));
        return static_cast<float>(std::min(rank, 127u) << 16 | lifted << 6 | bent);
    }

    TwigHeights TwigHeights::unpack(const float packed) {
        const auto bits = static_cast<uint32_t>(packed);
        return {.lift = (static_cast<float>(bits >> 6 & 1023u) / LIFT_STEPS * 2.0f - 1.0f) * LIFT, .bend = static_cast<float>(bits & 63u) / BEND_STEPS * BEND, .rank = bits >> 16};
    }

    VegetationMesh generateTwig(const LeafShape shape, const uint32_t seed, const uint32_t lod) {
        TwigBuilder builder{.shape = shape};
        MeshBuilder &mb = builder.mb;
        mb.mesh.castsShadow = false;
        mb.mesh.height = mb.mesh.radius = 1.0f;
        if (lod > 1 || shape == LeafShape::NEEDLES) return std::move(mb.mesh);
        const TwigLayout twig = twigLayout(shape);
        Rng rng(seed);

        // the main shoot hangs a little, the side shoots rise and fall in turn. Height above the card at their feet, and rise per length
        struct Rise {
            float foot, slope;
        };
        std::vector<Rise> rises;
        const auto sag = [](const float v) { return -0.09f * v * v; };
        for (size_t k = 0; k < twig.shoots.size(); ++k) {
            const TwigShoot &shoot = twig.shoots[k];
            const float length = std::max(glm::distance(shoot.from, shoot.to), 1e-3f);
            if (shoot.parent == k || (shoot.parent + 1 == k && k < 5)) {
                rises.push_back({sag(shoot.from.y), (sag(shoot.to.y) - sag(shoot.from.y)) / length});
            } else {
                rises.push_back({sag(shoot.from.y), (k % 2 ? 1.0f : -1.0f) * std::tan(rng.uniform(0.17f, 0.46f)) - 0.05f});
            }
        }
        const auto heightOn = [&](const uint32_t shoot, const glm::vec2 at) { return rises[shoot].foot + rises[shoot].slope * glm::distance(twig.shoots[shoot].from, at); };

        // thin round shoots, below all leaves
        for (uint32_t k = 0; k < static_cast<uint32_t>(twig.shoots.size()); ++k) {
            const TwigShoot &shoot = twig.shoots[k];
            const glm::vec2 along = glm::normalize(shoot.to - shoot.from), across = {-along.y, along.x};
            const uint32_t sides = lod == 0 ? 3 : 2;
            const auto first = static_cast<uint32_t>(mb.mesh.vertices.size());
            for (const glm::vec2 end: {shoot.from, shoot.to}) {
                for (uint32_t j = 0; j < sides; ++j) {
                    const float turn = 2.0f * PI * static_cast<float>(j) / static_cast<float>(sides);
                    const glm::vec2 out = shoot.radius * glm::vec2(std::cos(turn), lod == 0 ? std::sin(turn) : 0.0f);
                    builder.vertex(end + across * out.x, {heightOn(k, end) + out.y, 0.0f, 0}, 0, glm::vec2(1.0f), across * out.x - along * 1e-5f, VegetationMaterial::BARK);
                }
            }
            for (uint32_t j = 0; j < (lod == 0 ? sides : 1); ++j) {
                const uint32_t next = (j + 1) % sides;
                mb.triangle(first + j, first + next, first + sides + next);
                mb.triangle(first + j, first + sides + next, first + sides + j);
            }
        }

        const Hull hull = hullOf(shape);
        const Corners corners = cornersOf(hull, shape);
        for (uint32_t k = 0; k < static_cast<uint32_t>(twig.leaves.size()); ++k) {
            const TwigLeaf &leaf = twig.leaves[k];
            const Stand stand = {.foot = heightOn(leaf.shoot, leaf.base), .pitch = std::tan(rng.uniform(-0.45f, 0.35f)), .roll = std::tan(rng.uniform(-0.45f, 0.45f))};
            const uint32_t rank = k + 1;
            if (lod == 1) {
                std::array<uint32_t, 4> v = {};
                for (uint32_t c = 0; c < 4; ++c) v[c] = builder.leafVertex(leaf, stand, rank, corners.at[c].x, corners.at[c].y);

                // folded along the line from the foot to the tip
                mb.triangle(v[0], v[1], v[2]);
                mb.triangle(v[0], v[2], v[3]);
                continue;
            }

            // rows of a left, a middle and a right point; at a pointed end the three are one
            std::array<std::array<uint32_t, 3>, 4> rows = {};
            for (uint32_t r = 0; r < 4; ++r) {
                const float s = hull.along[r], half = hull.half[r];
                const uint32_t middle = builder.leafVertex(leaf, stand, rank, s, 0.0f);
                rows[r] = {middle, middle, middle};
                if (half > 0.0f) {
                    rows[r][0] = builder.leafVertex(leaf, stand, rank, s, -half);
                    rows[r][2] = builder.leafVertex(leaf, stand, rank, s, half);
                }
            }
            for (uint32_t r = 0; r < 3; ++r) {
                for (uint32_t side = 0; side < 2; ++side) {
                    const uint32_t a = rows[r][side], b = rows[r][side + 1], c = rows[r + 1][side + 1], d = rows[r + 1][side];
                    if (a != b) mb.triangle(a, b, c);
                    if (c != d) mb.triangle(a, c, d);
                }
            }
        }
        return std::move(mb.mesh);
    }
} // namespace merutilm::biome
