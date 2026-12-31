//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#include "MammalMeshes.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <future>
#include <stdexcept>
#include "SkinMesh.hpp"

namespace merutilm::biome {

    namespace {
        constexpr float TWO_PI = 6.2831853f;

        // MammalVertex::looks
        constexpr uint32_t MALES_ONLY = 1u << 16, FEMALES_ONLY = 1u << 17, LID = 1u << 18;

        /** First word of the file; its last byte counts the changes of the format. */
        constexpr uint32_t MAGIC = 0x324D4D42;

        uint32_t packUnit(const glm::vec3 &n) {
            const float sum = std::abs(n.x) + std::abs(n.y) + std::abs(n.z);
            glm::vec2 flat = glm::vec2(n.x, n.y) / sum;
            if (n.z < 0.0f) flat = (1.0f - glm::abs(glm::vec2(flat.y, flat.x))) * glm::vec2(flat.x < 0.0f ? -1.0f : 1.0f, flat.y < 0.0f ? -1.0f : 1.0f);
            const glm::ivec2 whole = glm::ivec2(glm::round(glm::clamp(flat, -1.0f, 1.0f) * 32767.0f));
            return static_cast<uint32_t>(whole.x & 0xffff) | static_cast<uint32_t>(whole.y & 0xffff) << 16;
        }

        uint32_t packShares(const std::array<float, 4> &shares) {
            uint32_t out = 0;
            for (size_t i = 0; i < 4; ++i) out |= static_cast<uint32_t>(std::lround(std::clamp(shares[i], 0.0f, 1.0f) * 255.0f)) << (8 * i);
            return out;
        }

        uint32_t packColour(const glm::vec3 &colour, const float fur) {
            return packShares({std::sqrt(colour.x), std::sqrt(colour.y), std::sqrt(colour.z), fur});
        }

        glm::vec3 painted(const MammalPlan &plan, const glm::vec3 &p, glm::vec3 colour) {
            for (const PaintPlan &paint: plan.coat.paints) {
                const glm::vec3 to = (glm::vec3(std::abs(p.x), p.y, p.z) - paint.at) / paint.reach;
                colour = glm::mix(colour, paint.colour, paint.strength * (1.0f - glm::smoothstep(0.55f, 1.15f, glm::length(to))));
            }
            return colour;
        }

        /** The bones of each point of a skin, evened out over its neighbours so that it bends without folds. */
        std::vector<FleshField::Weights> bonesOf(const FleshField &field, const SkinMesh &skin, const uint32_t rounds) {
            using Shares = std::array<float, BONES>;
            std::vector<Shares> all(skin.points.size(), Shares{});
            for (size_t i = 0; i < all.size(); ++i) {
                const FleshField::Weights weights = field.weights(skin.points[i]);
                for (size_t k = 0; k < 4; ++k) all[i][weights.bones[k]] += weights.shares[k];
            }
            for (uint32_t round = 0; round < rounds; ++round) {
                std::vector<Shares> sums = all;
                std::vector<float> counts(all.size(), 1.0f);
                for (const glm::uvec3 &face: skin.triangles) {
                    for (int32_t k = 0; k < 3; ++k) {
                        const uint32_t a = face[k], b = face[(k + 1) % 3];
                        for (size_t bone = 0; bone < BONES; ++bone) sums[a][bone] += all[b][bone];
                        counts[a] += 1.0f;
                    }
                }
                for (size_t i = 0; i < all.size(); ++i) {
                    for (size_t bone = 0; bone < BONES; ++bone) all[i][bone] = sums[i][bone] / counts[i];
                }
            }
            std::vector<FleshField::Weights> out(all.size());
            for (size_t i = 0; i < all.size(); ++i) out[i] = FleshField::strongest(all[i]);
            return out;
        }

        /** Adds hard parts, each moved by one bone, to a body. */
        class Sculptor {
            const MammalPlan &plan;
            const FleshField &field;
            MammalMeshes::Body &body;
            size_t detail;
            std::ptrdiff_t skinPoints;

        public:
            Sculptor(const MammalPlan &plan, const FleshField &field, MammalMeshes::Body &body, const size_t detail) : plan(plan), field(field), body(body), detail(detail), skinPoints(static_cast<std::ptrdiff_t>(body.vertices.size())) {}

            void add(const glm::vec3 &at, const glm::vec3 &normal, const glm::vec3 &colour, const float fur, const Bone bone, const uint32_t flags = 0) {
                body.vertices.push_back({at, packUnit(normal), packColour(colour, fur), static_cast<uint32_t>(bone), 255u, 230u | (fur > 0.0f ? plan.coat.pattern << 8 : 0u) | flags});
            }

            /** Two triangles for each square of a net of rows and columns that begins at a vertex. */
            void weave(const uint32_t first, const int32_t rows, const int32_t columns, const bool turned = false) {
                for (int32_t i = 0; i + 1 < rows; ++i) {
                    for (int32_t k = 0; k + 1 < columns; ++k) {
                        const uint32_t a = first + static_cast<uint32_t>(i * columns + k), b = a + 1, c = a + static_cast<uint32_t>(columns), d = c + 1;
                        if (turned) body.indices.insert(body.indices.end(), {a, b, d, a, d, c});
                        else body.indices.insert(body.indices.end(), {a, d, b, a, c, d});
                    }
                }
            }

            void addSpike(const SpikePlan &spike, const float side) {
                constexpr std::array<int32_t, MammalMeshes::DETAILS> SIDES = {9, 6, 4, 3}, STEPS = {7, 4, 2, 1};
                const int32_t sides = SIDES[detail] * (spike.flatEnd ? 2 : 1);
                const auto last = static_cast<int32_t>(spike.line.size()) - 1;
                const int32_t steps = spike.rings > 0 && detail == 0 ? std::max(spike.rings * 4 / last, STEPS[detail]) : STEPS[detail];
                const auto at = [&](const float along) {
                    const int32_t i = std::clamp(static_cast<int32_t>(along), 0, last - 1);
                    const auto node = [&](const int32_t k) { return spike.line[std::clamp(k, 0, last)] * glm::vec3(side, 1.0f, 1.0f); };
                    const glm::vec3 a = node(i - 1), b = node(i), c = node(i + 1), d = node(i + 2);
                    const float u = along - static_cast<float>(i);
                    return 0.5f * (2.0f * b + (c - a) * u + (2.0f * a - 5.0f * b + 4.0f * c - d) * u * u + (3.0f * b - a - 3.0f * c + d) * u * u * u);
                };
                const auto first = static_cast<uint32_t>(body.vertices.size());
                const uint32_t flags = spike.wearer == SpikePlan::Wearer::MALES ? MALES_ONLY : spike.wearer == SpikePlan::Wearer::FEMALES ? FEMALES_ONLY : 0u;
                const Bone bone = side > 0.0f ? spike.bone : mirroredBone(spike.bone);
                // the last rows close it, round or flat
                const int32_t caps = detail < 2 ? 3 : 1, rows = last * steps + 1 + caps;
                glm::vec3 across = {side, 0.0f, 0.0f};
                for (int32_t i = 0; i < rows; ++i) {
                    const int32_t cap = std::max(i - last * steps, 0);
                    const float along = static_cast<float>(i - cap) / static_cast<float>(steps), share = along / static_cast<float>(last);
                    const glm::vec3 way = glm::normalize(at(std::min(along + 0.05f, static_cast<float>(last))) - at(std::max(along - 0.05f, 0.0f)));

                    // carried on without a twist
                    across = glm::normalize(across - way * glm::dot(across, way));
                    const glm::vec3 up = glm::cross(way, across);
                    const float swell = spike.rings > 0 ? 1.0f + spike.swell * std::sin(TWO_PI * share * static_cast<float>(spike.rings)) * (1.0f - glm::smoothstep(0.7f, 0.9f, share)) : 1.0f;

                    const float closes = 0.25f * TWO_PI * static_cast<float>(cap) / static_cast<float>(caps), point = std::max(std::cos(closes), 0.02f);
                    const float beyond = spike.flatEnd ? 0.0f : spike.thin * std::sin(closes);
                    const float thick = glm::mix(spike.thick, spike.thin, share) * swell * point;
                    const glm::vec3 colour = glm::mix(spike.colour, spike.tip, share * share) * (1.0f + 1.5f * (swell - 1.0f));
                    for (int32_t k = 0; k <= sides; ++k) {
                        const float a = TWO_PI * static_cast<float>(k) / static_cast<float>(sides);
                        const glm::vec3 out = across * std::cos(a) * spike.flat + up * std::sin(a);
                        const glm::vec3 around = glm::normalize(across * std::cos(a) + up * std::sin(a) * spike.flat);
                        const glm::vec3 normal = cap > 0 && spike.flatEnd ? way : glm::normalize(around * std::max(std::cos(closes), 0.0f) + way * std::sin(closes));
                        add(at(along) + out * thick + (i == 0 ? -1.6f * thick : beyond) * way, normal, colour, 0.0f, bone, flags);
                    }
                }
                weave(first, rows, sides + 1, true);
            }

            /** A leaf rolled to a cup, with an inner and an outer side. */
            void addEar(const float side) {
                const EarPlan &ear = plan.ear;
                if (ear.wide < 0.0f) return;
                if (!ear.outline.empty()) {
                    addSheet(side);
                    return;
                }
                const glm::vec3 turned = {side, 1.0f, 1.0f};

                // it grows out of the head, not on it
                const glm::vec3 root = glm::mix(ear.root, ear.tip, -0.14f) * turned, way = ear.tip * turned - root;
                const float length = glm::length(way);
                const glm::vec3 up = way / length;
                const glm::vec3 open = glm::normalize(ear.open * turned - up * glm::dot(ear.open * turned, up)), across = glm::cross(up, open);
                constexpr std::array<int32_t, MammalMeshes::DETAILS> ROWS = {15, 9, 5, 3}, COLUMNS = {9, 5, 5, 3};
                const int32_t rows = ROWS[detail], columns = COLUMNS[detail];
                const Bone bone = side > 0.0f ? Bone::EAR_LEFT : Bone::EAR_RIGHT;
                for (const bool inner: {false, true}) {
                    const auto first = static_cast<uint32_t>(body.vertices.size());
                    for (int32_t i = 0; i < rows; ++i) {
                        const float u = std::sin(0.25f * TWO_PI * static_cast<float>(i) / static_cast<float>(rows - 1));

                        // narrow at the root, widest below the middle, pointed
                        const float wide = ear.wide * (0.24f + 0.76f * std::sin(0.5f * TWO_PI * std::min(0.12f + 0.88f * std::pow(u, 0.85f), 1.0f))) * glm::mix(std::pow(1.0f - u * u * u, 0.6f), std::sqrt(1.0f - std::pow(std::max(u - 0.4f, 0.0f) / 0.6f, 2.0f)), ear.round) + 0.0006f;
                        const float curl = glm::mix(1.9f, 0.45f, glm::smoothstep(0.0f, 0.75f, u));
                        for (int32_t k = 0; k < columns; ++k) {
                            const float v = 2.0f * static_cast<float>(k) / static_cast<float>(columns - 1) - 1.0f, a = v * curl;
                            const float round = wide / std::max(std::sin(std::min(curl, 1.5708f)), 0.3f);
                            const glm::vec3 out = across * std::sin(a) - open * std::cos(a);
                            const glm::vec3 at = root + way * u + round * (out + open) + (inner ? open * 0.32f * wide * (1.0f - v * v) * (1.0f - u * u) : glm::vec3(0.0f));
                            const glm::vec3 colour = painted(plan, at, inner ? glm::mix(ear.inside, plan.coat.back, 0.5f * std::abs(v)) : plan.coat.back * (1.0f - 0.25f * u));
                            add(at, inner ? -out : out, colour, inner ? 0.4f : 0.8f, bone);
                        }
                    }
                    weave(first, rows, columns, inner == (side > 0.0f));
                }
            }

            /** The big thin ear of an elephant. */
            void addSheet(const float side) {
                const std::vector<glm::vec3> &outline = plan.ear.outline;
                const auto count = static_cast<int32_t>(outline.size());

                // the last two nodes lie at the root
                const auto curve = [&](const float along, const bool root) {
                    const auto node = [&](int32_t k) {
                        if (root) return outline[k <= 0 ? 0 : k == 1 ? count - 1 : count - 2];
                        return outline[std::clamp(k, 0, count - 2)];
                    };
                    const int32_t last = root ? 2 : count - 2;
                    const float t = along * static_cast<float>(last);
                    const int32_t i = std::clamp(static_cast<int32_t>(t), 0, last - 1);
                    const glm::vec3 a = node(i - 1), b = node(i), c = node(i + 1), d = node(i + 2);
                    const float u = t - static_cast<float>(i);
                    return 0.5f * (2.0f * b + (c - a) * u + (2.0f * a - 5.0f * b + 4.0f * c - d) * u * u + (3.0f * b - a - 3.0f * c + d) * u * u * u);
                };
                constexpr std::array<int32_t, MammalMeshes::DETAILS> ROWS = {19, 11, 6, 4}, COLUMNS = {12, 7, 4, 3};
                const int32_t rows = ROWS[detail], columns = COLUMNS[detail];
                std::vector<glm::vec3> net(static_cast<size_t>(rows * columns));
                const auto of = [&](const int32_t i, const int32_t k) -> glm::vec3 & { return net[static_cast<size_t>(std::clamp(i, 0, rows - 1) * columns + std::clamp(k, 0, columns - 1))]; };
                std::vector<float> least(net.size());
                for (int32_t i = 0; i < rows; ++i) {
                    for (int32_t k = 0; k < columns; ++k) {
                        const float u = static_cast<float>(i) / static_cast<float>(rows - 1), v = static_cast<float>(k) / static_cast<float>(columns - 1);
                        const glm::vec3 root = curve(u, true), rim = curve(u, false);
                        glm::vec3 p = glm::mix(root, rim, v);

                        // where the rim meets the head it lies close to it
                        const float loose = glm::smoothstep(0.0f, 0.35f, glm::distance(root, rim));
                        p.x += loose * (0.035f * v * std::sin(9.0f * u + 2.0f * v) + 0.20f * v);

                        // it lies on the shoulder, never in it
                        const float free = 0.085f * std::min(4.0f * v, 1.0f) - 0.045f;
                        for (uint32_t step = 0; step < 12; ++step) p.x += std::max(free - field.distance(p), 0.0f);
                        of(i, k) = p;
                        least[static_cast<size_t>(i * columns + k)] = p.x;
                    }
                }
                for (uint32_t round = 0; round < 12; ++round) {
                    const std::vector<glm::vec3> before = net;
                    for (int32_t i = 0; i < rows; ++i) {
                        for (int32_t k = 1; k + 1 < columns; ++k) {
                            const size_t own = static_cast<size_t>(i * columns + k), row = static_cast<size_t>(columns);
                            const float beside = i > 0 && i + 1 < rows ? 0.25f * (before[own - row].x + before[own + row].x + before[own - 1].x + before[own + 1].x) : 0.5f * (before[own - 1].x + before[own + 1].x);
                            net[own].x = std::max(beside, least[own]);
                        }
                    }
                }
                const glm::vec3 turned = {side, 1.0f, 1.0f};
                for (const bool inner: {false, true}) {
                    const auto first = static_cast<uint32_t>(body.vertices.size());
                    for (int32_t i = 0; i < rows; ++i) {
                        for (int32_t k = 0; k < columns; ++k) {
                            glm::vec3 out = glm::cross(of(i + 1, k) - of(i - 1, k), of(i, k + 1) - of(i, k - 1));
                            out = glm::length(out) > 1e-8f ? glm::normalize(out) : glm::vec3(1.0f, 0.0f, 0.0f);
                            if (out.x < 0.0f) out = -out;
                            const float thick = 0.022f * (1.0f - 0.7f * static_cast<float>(k) / static_cast<float>(columns - 1));
                            add((of(i, k) + (inner ? -thick : thick) * out) * turned, (inner ? -out : out) * turned, inner ? plan.ear.inside : plan.coat.back, 0.6f, side > 0.0f ? Bone::EAR_LEFT : Bone::EAR_RIGHT);
                        }
                    }
                    weave(first, rows, columns, inner == (side > 0.0f));
                }
            }

            /** The dark line between the lips, from its corner to the front. */
            void addMouth(const float side) {
                const int32_t steps = detail == 0 ? 14 : 7;
                const float size = plan.head.back().high;
                const Flesh::Node &tip = plan.head.back();
                const glm::vec3 whole = tip.at - plan.poll, way = glm::normalize(whole), down = glm::normalize(glm::vec3(0.0f, -way.z, way.y));
                const auto first = static_cast<uint32_t>(body.vertices.size());
                for (int32_t i = 0; i <= steps; ++i) {
                    const float share = static_cast<float>(i) / static_cast<float>(steps), along = glm::mix(plan.mouth, 1.0f, share);

                    // around the front
                    const float turn = 0.25f * TWO_PI * glm::smoothstep(0.72f, 1.0f, share);
                    const glm::vec3 from = plan.poll + along * whole + (0.42f + 0.15f * (1.0f - share)) * size * down;
                    const glm::vec3 at = field.onSkin(from + 1.1f * tip.wide * (glm::vec3(std::cos(turn), 0.0f, 0.0f) + way * std::sin(turn)), 12), normal = field.normal(at);
                    const float thick = size * 0.045f * (0.4f + 0.6f * share);
                    for (const float edge: {-1.0f, 1.0f}) add((at + 0.035f * size * normal + edge * thick * down) * glm::vec3(side, 1.0f, 1.0f), normal * glm::vec3(side, 1.0f, 1.0f), 0.25f * plan.coat.back, 0.5f, Bone::HEAD);
                }
                weave(first, steps + 1, 2, side > 0.0f);
            }

            /** An eye or a nostril; it moves with the skin around it. iris: around a dark pupil that looks along sight; lid: only the upper part, of the colour of the skin */
            void addBall(const glm::vec3 &middle, const float size, const glm::vec3 &colour, const glm::vec3 &sight = {}, const bool lid = false) {
                const MammalVertex skin = *std::ranges::min_element(body.vertices.begin(), body.vertices.begin() + skinPoints, {}, [&](const MammalVertex &v) { return glm::distance(v.position, middle); });
                const int32_t rows = detail == 0 ? 8 : 5, columns = detail == 0 ? 11 : 7;
                const auto first = static_cast<uint32_t>(body.vertices.size());
                for (int32_t i = 0; i < rows; ++i) {
                    const float a = (lid ? 0.15f : 0.5f) * TWO_PI * static_cast<float>(i) / static_cast<float>(rows - 1);
                    for (int32_t k = 0; k < columns; ++k) {
                        const float b = TWO_PI * static_cast<float>(k) / static_cast<float>(columns - 1);
                        const glm::vec3 out = {std::sin(a) * std::cos(b), std::cos(a), std::sin(a) * std::sin(b)};

                        // a ring of colour around the pupil, dark toward the white
                        const float seen = glm::dot(out, sight);
                        const float ring = glm::smoothstep(0.97f, 0.90f, seen) * glm::smoothstep(0.45f, 0.62f, seen);
                        const glm::vec3 own = lid || glm::length(sight) == 0.0f ? colour : glm::mix(glm::vec3(0.006f, 0.004f, 0.003f), colour, ring);
                        add(middle + out * size, out, own, lid ? 0.7f : 0.0f, Bone::HEAD);
                        body.vertices.back().bones = skin.bones;
                        body.vertices.back().shares = skin.shares;
                        if (lid) body.vertices.back().looks |= LID | static_cast<uint32_t>(std::lround(size * 1e5f)) << 19;
                    }
                }
                weave(first, rows, columns, true);
            }
        };

        glm::vec3 colourAt(const MammalPlan &plan, const glm::vec3 &p, const glm::vec3 &normal, const FleshField::Weights &weights) {
            const CoatPlan &coat = plan.coat;

            // the trunk: light below
            const float bottom = plan.fore.joints[2].at.y;
            const float under = glm::smoothstep(0.15f, 0.85f, -normal.y) * glm::smoothstep(0.55f, 0.75f, p.y / bottom);
            glm::vec3 colour = glm::mix(coat.back, coat.belly, std::max(under, coat.edge * (1.0f - glm::smoothstep(bottom, bottom * 1.35f, p.y)) * glm::smoothstep(0.85f, 1.05f, p.y / bottom)));
            float leg = 0, hoof = 0;
            for (size_t i = 0; i < 4; ++i) {
                const size_t bone = weights.bones[i], own = bone >= static_cast<size_t>(Bone::SCAPULA) ? (bone - static_cast<size_t>(Bone::SCAPULA)) % LEG_BONES : 99;

                // from below the elbow and the knee on
                const std::vector<LegPlan::Joint> &joints = (own < 5 ? plan.fore : plan.hind).joints;
                const float knee = joints[own < 5 ? 2 : 1].at.y, below = joints[own < 5 ? 3 : 2].at.y;
                const float down = own == 2 || own == 6 ? glm::smoothstep(knee, glm::mix(knee, below, 0.7f), p.y) : 1.0f;
                if (own == 2 || own == 3 || own == 4 || own >= 6) leg += own < 99 ? down * weights.shares[i] : 0.0f;
                if (own == 4 || own == 8) hoof += weights.shares[i];
            }
            colour = glm::mix(colour, coat.legs, leg);
            colour = painted(plan, p, colour);
            const float sole = plan.toes == 2 ? plan.fore.sole.y * 0.62f : 0.0f;
            return glm::mix(colour, coat.hooves, hoof * (1.0f - glm::smoothstep(0.85f * sole, sole + 0.004f, p.y)));
        }
    } // namespace

    std::vector<Flesh> MammalMeshes::fleshOf(const MammalPlan &plan) {
        const float size = plan.pelvis.y;

        // the neck grows out of the trunk
        const auto root = std::ranges::find(plan.spine, Bone::NECK, &Flesh::Node::bone);
        std::vector<Flesh> out = {{{plan.spine.begin(), root + 1}, 0.06f * size}, {{root, plan.spine.end()}, 0.16f * size}, {plan.head, 0.05f * size}, {plan.tail, 0.02f * size}};
        for (const Flesh &muscle: plan.muscles) out.push_back(muscle);
        for (const SpikePlan &spike: plan.spikes) {
            if (!spike.base) continue;
            const glm::vec3 root = spike.line[0], way = glm::normalize(spike.line[1] - root);
            out.push_back({{{root - 1.2f * spike.thick * way, 1.2f * spike.thick, 1.2f * spike.thick, Bone::HEAD}, {root + 0.4f * spike.thick * way, 1.12f * spike.thick, 1.12f * spike.thick, Bone::HEAD}}, 1.2f * spike.thick});
        }
        if (plan.ear.base) {
            const glm::vec3 root = plan.ear.root, way = glm::normalize(plan.ear.tip - root);
            const float thick = 0.62f * plan.ear.wide;
            out.push_back({{{root - 1.5f * thick * way, 1.1f * thick, 1.1f * thick, Bone::HEAD}, {root + 0.4f * thick * way, 0.75f * thick, 0.75f * thick, Bone::HEAD}}, 0.8f * thick});
        }

        for (const bool hind: {false, true}) {
            const LegPlan &leg = hind ? plan.hind : plan.fore;
            const auto count = static_cast<uint32_t>(leg.joints.size());
            Flesh strand = {.nodes = {}, .blend = 0.055f * size};

            // the shoulder and the thigh melt into the trunk
            Flesh root = {.nodes = {}, .blend = (hind ? 0.11f : 0.17f) * size};
            const Bone first = hind ? Bone::FEMUR : Bone::SCAPULA;
            for (uint32_t i = 0; i + 1 < count; ++i) {
                const LegPlan::Joint &joint = leg.joints[i];
                const auto own = static_cast<Bone>(static_cast<uint32_t>(first) + i);
                if (i <= 1) root.nodes.push_back({joint.at, joint.wide, joint.high, own});
                if (i > 0) strand.nodes.push_back({joint.at, joint.wide, joint.high, own});
                if (joint.middle.x > 0.0f) strand.nodes.push_back({0.5f * (joint.at + leg.joints[i + 1].at), joint.middle.x, joint.middle.y, own});
            }

            // the foot: the pastern ends in the toes
            const LegPlan::Joint &ankle = leg.joints[count - 2], &toe = leg.joints[count - 1];
            const Bone bone = hind ? Bone::HIND_HOOF : Bone::FORE_HOOF;
            const float wide = leg.sole.x, long_ = leg.sole.y;
            out.push_back(root);
            out.push_back(strand);
            if (plan.toes == 0) {
                // a round pillar
                const float middle = glm::mix(ankle.at.z, toe.at.z, 0.4f);
                out.push_back({{{ankle.at, ankle.wide, ankle.high, bone}, {{toe.at.x, 0.02f * size, middle}, wide, 0.5f * long_, bone}, {{toe.at.x, -0.05f * size, middle}, wide, 0.5f * long_, bone}}, 0.04f * size});
                continue;
            }
            for (uint32_t k = 0; k < plan.toes; ++k) {
                const float side = plan.toes == 1 ? 0.0f : 2.0f * static_cast<float>(k) / static_cast<float>(plan.toes - 1) - 1.0f;
                const float own = plan.toes == 2 ? 0.50f * wide : 0.34f * wide, x = side * (wide - own);
                const float high = plan.toeHigh * (plan.toes == 2 ? 0.34f : 0.24f) * long_;

                // the outer toes of a paw are shorter
                const float back = plan.toes > 2 ? 0.16f * long_ * side * side : 0.0f;

                // the pads of a camel lie flat
                const bool pad = plan.toeHigh < 0.7f;
                const glm::vec3 front = {toe.at.x + x, 0.55f * high, toe.at.z - 0.22f * long_ - back};
                out.push_back({{{{ankle.at.x + 0.35f * x, ankle.at.y, ankle.at.z}, 0.62f * ankle.wide, 0.8f * ankle.high, bone},
                                {{toe.at.x + 0.75f * x, 0.8f * high + (pad ? 0.06f : 0.25f) * ankle.at.y, glm::mix(ankle.at.z, toe.at.z - 0.55f * long_, 0.7f)}, 1.05f * own, 1.05f * high, bone},
                                {front, own, 0.85f * high, bone}},
                               (plan.toes == 2 && !pad ? 0.006f : 0.016f) * size});
            }
        }
        if (!plan.trunk.empty()) {
            Flesh trunk = {.nodes = {}, .blend = 0.04f * size};
            for (size_t i = 0; i < plan.trunk.size(); ++i) {
                const float share = static_cast<float>(i) / static_cast<float>(plan.trunk.size() - 1), thick = glm::mix(0.100f, 0.029f, std::pow(share, 0.7f)) * size;
                trunk.nodes.push_back({plan.trunk[i], thick, thick, static_cast<Bone>(static_cast<size_t>(Bone::TRUNK) + std::min<size_t>(i, 3))});
            }
            out.push_back(trunk);
        }
        return out;
    }

    std::array<MammalMeshes::Body, MammalMeshes::DETAILS> MammalMeshes::build(const MammalPlan &plan) {
        std::vector<Flesh> flesh = fleshOf(plan);
        const glm::vec3 bare = FleshField(flesh).onSkin(plan.eye);

        // a brow over the eye
        const glm::vec3 brow = bare + plan.eyeSize * glm::vec3(-0.75f, 0.95f, 0.0f);
        flesh.push_back({{{brow - glm::vec3(0.0f, 0.0f, 1.1f * plan.eyeSize), 0.8f * plan.eyeSize, 0.8f * plan.eyeSize, Bone::HEAD}, {brow + glm::vec3(0.0f, 0.0f, 0.8f * plan.eyeSize), 0.65f * plan.eyeSize, 0.65f * plan.eyeSize, Bone::HEAD}}, 1.2f * plan.eyeSize});
        const FleshField field(flesh);
        std::array<Body, DETAILS> bodies;
        SkinMesh skin = SkinMesh::wrap(field, plan.grain);
        const glm::vec3 eyeAt = field.onSkin(bare);
        for (size_t detail = 0; detail < DETAILS; ++detail) {
            skin = skin.simplified(TRIANGLES[detail]);
            Body &body = bodies[detail];
            constexpr std::array<uint32_t, DETAILS> ROUNDS = {15, 7, 3, 1};
            const std::vector<FleshField::Weights> bones = bonesOf(field, skin, ROUNDS[detail]);
            for (size_t i = 0; i < skin.points.size(); ++i) {
                const glm::vec3 at = field.onSkin(skin.points[i]), normal = field.normal(at);
                const FleshField::Weights &weights = bones[i];

                // how much of the sky the body itself hides
                float sky = 1.0f;
                for (const float away: {0.05f, 0.12f, 0.25f}) {
                    const float step = away * plan.pelvis.y;
                    sky *= std::clamp(0.35f + 0.65f * field.distance(at + step * normal) / step, 0.35f, 1.0f);
                }

                // dark skin around the eye
                const float rim = glm::mix(0.35f, 1.0f, glm::smoothstep(1.2f, 2.3f, glm::distance(glm::vec3(std::abs(at.x), at.y, at.z), eyeAt) / plan.eyeSize));
                const uint32_t moved = weights.bones[0] | weights.bones[1] << 8 | weights.bones[2] << 16 | static_cast<uint32_t>(weights.bones[3]) << 24;
                body.vertices.push_back({at, packUnit(normal), packColour(colourAt(plan, at, normal, weights) * rim, 1.0f), moved, packShares(weights.shares),
                                         static_cast<uint32_t>(255.0f * sky) | plan.coat.pattern << 8});
            }
            for (const glm::uvec3 &face: skin.triangles) body.indices.insert(body.indices.end(), {face.x, face.y, face.z});
            Sculptor sculptor(plan, field, body, detail);
            for (const float side: {1.0f, -1.0f}) {
                sculptor.addEar(side);
                const glm::vec3 turned = {side, 1.0f, 1.0f};
                if (detail < 3) {
                    // half of it looks out of the skin
                    const glm::vec3 eye = field.onSkin(bare * turned);
                    const glm::vec3 out = field.normal(eye), middle = eye - 0.48f * plan.eyeSize * out;
                    sculptor.addBall(middle, plan.eyeSize, plan.iris, glm::normalize(out + glm::vec3(0.0f, -0.1f, 0.25f)));
                    sculptor.addBall(middle + glm::vec3(0.0f, 0.04f * plan.eyeSize, 0.0f), 1.13f * plan.eyeSize, 0.35f * colourAt(plan, eye, out, field.weights(eye)), {}, true);
                }
                if (detail < 2 && plan.trunk.empty()) {
                    sculptor.addMouth(side);
                    const Flesh::Node &tip = plan.head.back();
                    const glm::vec3 way = glm::normalize(tip.at - plan.poll);
                    const glm::vec3 nostril = plan.nostril.y > 0.0f ? plan.nostril * turned : field.onSkin(tip.at + (glm::vec3(plan.nostrilApart, 0.45f, 0.0f) + (1.2f - 0.7f * plan.nostrilApart) * way) * tip.wide * turned);
                    sculptor.addBall(nostril - 0.12f * tip.wide * field.normal(nostril), 0.17f * tip.wide, {0.006f, 0.004f, 0.004f});
                }
                for (const SpikePlan &spike: plan.spikes) {
                    const bool middle = std::ranges::all_of(spike.line, [](const glm::vec3 &p) { return std::abs(p.x) < 1e-4f; });
                    if ((side > 0.0f || (!middle && !spike.oneSided)) && (!spike.fine || detail < 2)) sculptor.addSpike(spike, side);
                }
            }
        }
        return bodies;
    }

    MammalMeshes MammalMeshes::computed() {
        MammalMeshes out;
        std::array<std::future<std::array<Body, DETAILS>>, MAMMALS> builders;
        for (size_t i = 0; i < MAMMALS; ++i) builders[i] = std::async(std::launch::async, [i] { return build(planOf(static_cast<Mammal>(i))); });
        for (size_t i = 0; i < MAMMALS; ++i) {
            const auto bodies = builders[i].get();
            for (size_t detail = 0; detail < DETAILS; ++detail) {
                const Body &body = bodies[detail];
                out.ranges[i][detail] = {static_cast<uint32_t>(out.indices.size()), static_cast<uint32_t>(body.indices.size()), static_cast<uint32_t>(out.vertices.size())};
                out.vertices.insert(out.vertices.end(), body.vertices.begin(), body.vertices.end());
                out.indices.insert(out.indices.end(), body.indices.begin(), body.indices.end());
            }
        }
        return out;
    }

    void MammalMeshes::save(const std::filesystem::path &path) const {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        const std::array<uint32_t, 3> header = {MAGIC, static_cast<uint32_t>(vertices.size()), static_cast<uint32_t>(indices.size())};
        const auto write = [&](const void *data, const size_t size) { file.write(static_cast<const char *>(data), static_cast<std::streamsize>(size)); };
        write(header.data(), sizeof(header));
        write(ranges.data(), sizeof(ranges));
        write(vertices.data(), vertices.size() * sizeof(MammalVertex));
        write(indices.data(), indices.size() * sizeof(uint32_t));
        file.close();
        if (!file) throw std::runtime_error("Cannot write " + path.string());
    }

    MammalMeshes MammalMeshes::load(const std::filesystem::path &path) {
        std::ifstream file(path, std::ios::binary);
        std::array<uint32_t, 3> header = {};
        MammalMeshes out;
        const auto read = [&](void *data, const size_t size) { file.read(static_cast<char *>(data), static_cast<std::streamsize>(size)); };
        read(header.data(), sizeof(header));
        if (!file || header[0] != MAGIC) throw std::runtime_error("No file of mammals: " + path.string());
        read(out.ranges.data(), sizeof(out.ranges));
        out.vertices.resize(header[1]);
        out.indices.resize(header[2]);
        read(out.vertices.data(), out.vertices.size() * sizeof(MammalVertex));
        read(out.indices.data(), out.indices.size() * sizeof(uint32_t));
        if (!file) throw std::runtime_error("Incomplete file of mammals: " + path.string());
        return out;
    }
} // namespace merutilm::biome
