//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#include "MaterialBake.hpp"
#include "render/MaterialLayers.hpp"
#include "vegetation/LeafTwig.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>

#include <glm/glm.hpp>

namespace merutilm::biome {

    namespace {
        constexpr float PI = 3.14159265358979f;

        // ---------------- tileable noise on the unit square ----------------

        uint32_t hash3(uint32_t x, uint32_t y, uint32_t seed) {
            uint32_t h = x * 0x8da6b343u ^ y * 0xd8163841u ^ seed * 0xcb1ab31fu;
            h ^= h >> 15;
            h *= 0x2c1b3c6du;
            h ^= h >> 12;
            h *= 0x297a2d39u;
            h ^= h >> 15;
            return h;
        }

        float hashFloat(uint32_t x, uint32_t y, uint32_t seed) { return static_cast<float>(hash3(x, y, seed) >> 8) / 16777216.0f; }

        int32_t wrap(const int32_t i, const int32_t period) { return ((i % period) + period) % period; }

        /** Gradient noise, period `period` lattice cells across the unit square; result about [-1, 1]. */
        float gnoise(const float u, const float v, const int32_t period, const uint32_t seed) {
            const float x = u * static_cast<float>(period), y = v * static_cast<float>(period);
            const int32_t ix = static_cast<int32_t>(std::floor(x)), iy = static_cast<int32_t>(std::floor(y));
            const float fx = x - static_cast<float>(ix), fy = y - static_cast<float>(iy);
            const auto grad = [&](const int32_t cx, const int32_t cy, const float dx, const float dy) {
                const float a = hashFloat(wrap(cx, period), wrap(cy, period), seed) * 2.0f * PI;
                return std::cos(a) * dx + std::sin(a) * dy;
            };
            const float n00 = grad(ix, iy, fx, fy), n10 = grad(ix + 1, iy, fx - 1, fy);
            const float n01 = grad(ix, iy + 1, fx, fy - 1), n11 = grad(ix + 1, iy + 1, fx - 1, fy - 1);
            const float sx = fx * fx * fx * (fx * (fx * 6 - 15) + 10), sy = fy * fy * fy * (fy * (fy * 6 - 15) + 10);
            return 1.41f * (n00 + (n10 - n00) * sx + (n01 - n00) * sy + (n00 - n10 - n01 + n11) * sx * sy);
        }

        /** Anisotropic variant: separate lattice periods along u and v (still tileable). */
        float gnoise2(const float u, const float v, const int32_t px, const int32_t py, const uint32_t seed) {
            const float x = u * static_cast<float>(px), y = v * static_cast<float>(py);
            const int32_t ix = static_cast<int32_t>(std::floor(x)), iy = static_cast<int32_t>(std::floor(y));
            const float fx = x - static_cast<float>(ix), fy = y - static_cast<float>(iy);
            const auto grad = [&](const int32_t cx, const int32_t cy, const float dx, const float dy) {
                const float a = hashFloat(wrap(cx, px), wrap(cy, py), seed) * 2.0f * PI;
                return std::cos(a) * dx + std::sin(a) * dy;
            };
            const float n00 = grad(ix, iy, fx, fy), n10 = grad(ix + 1, iy, fx - 1, fy);
            const float n01 = grad(ix, iy + 1, fx, fy - 1), n11 = grad(ix + 1, iy + 1, fx - 1, fy - 1);
            const float sx = fx * fx * fx * (fx * (fx * 6 - 15) + 10), sy = fy * fy * fy * (fy * (fy * 6 - 15) + 10);
            return 1.41f * (n00 + (n10 - n00) * sx + (n01 - n00) * sy + (n00 - n10 - n01 + n11) * sx * sy);
        }

        float fbm(const float u, const float v, const int32_t period, const int32_t octaves, const uint32_t seed,
                  const float gain = 0.5f) {
            float sum = 0, amp = 1, norm = 0;
            int32_t p = period;
            for (int32_t o = 0; o < octaves; ++o) {
                sum += amp * gnoise(u, v, p, seed + o * 17u);
                norm += amp;
                amp *= gain;
                p *= 2;
            }
            return sum / norm;
        }

        struct Cell {
            float f1, f2;
            uint32_t id;
        };

        /** Worley noise (tileable), distances in cell units. */
        Cell worley(const float u, const float v, const int32_t period, const uint32_t seed) {
            const float x = u * static_cast<float>(period), y = v * static_cast<float>(period);
            const int32_t ix = static_cast<int32_t>(std::floor(x)), iy = static_cast<int32_t>(std::floor(y));
            Cell c{9, 9, 0};
            for (int32_t dy = -1; dy <= 1; ++dy) {
                for (int32_t dx = -1; dx <= 1; ++dx) {
                    const int32_t cx = wrap(ix + dx, period), cy = wrap(iy + dy, period);
                    const float px = static_cast<float>(ix + dx) + hashFloat(cx, cy, seed);
                    const float py = static_cast<float>(iy + dy) + hashFloat(cx, cy, seed + 1);
                    const float d = std::hypot(px - x, py - y);
                    if (d < c.f1) {
                        c.f2 = c.f1;
                        c.f1 = d;
                        c.id = hash3(cx, cy, seed + 2);
                    } else if (d < c.f2) {
                        c.f2 = d;
                    }
                }
            }
            return c;
        }

        float smooth(const float e0, const float e1, const float x) {
            const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
            return t * t * (3 - 2 * t);
        }

        glm::vec3 mix3(const glm::vec3 a, const glm::vec3 b, const float t) { return a + (b - a) * t; }

        struct Rng {
            uint32_t state;
            float next() {
                state = state * 747796405u + 2891336453u;
                const uint32_t w = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
                return static_cast<float>(((w >> 22u) ^ w) >> 8) / 16777216.0f;
            }
            float range(const float a, const float b) { return a + (b - a) * next(); }
        };

        // ---------------- layer canvas ----------------

        struct Canvas {
            int32_t size;
            bool tile;
            std::vector<glm::vec3> albedo;
            std::vector<float> height, rough, ao, alpha;
            std::vector<glm::vec2> normalExtra; // tangent normal offsets from shapes (leaf folds)

            Canvas(const int32_t s, const bool tiling) :
                size(s), tile(tiling), albedo(s * s, glm::vec3(0)), height(s * s, 0), rough(s * s, 0.9f), ao(s * s, 1),
                alpha(s * s, 1), normalExtra(s * s, glm::vec2(0)) {}

            [[nodiscard]] int32_t index(int32_t x, int32_t y) const {
                if (tile) return wrap(y, size) * size + wrap(x, size);
                x = std::clamp(x, 0, size - 1);
                y = std::clamp(y, 0, size - 1);
                return y * size + x;
            }

            template<typename F>
            void forEach(F &&f) {
                for (int32_t y = 0; y < size; ++y) {
                    for (int32_t x = 0; x < size; ++x) {
                        f(y * size + x, (static_cast<float>(x) + 0.5f) / static_cast<float>(size),
                          (static_cast<float>(y) + 0.5f) / static_cast<float>(size));
                    }
                }
            }

            /**
             * Stamp an oriented shape: f(i, s, t) with s along `dir` from `origin` (0..length) and t across
             * (-width..width), called for every texel in the shape's bounding box (wrapped when tiling).
             */
            template<typename F>
            void stamp(const glm::vec2 origin, const glm::vec2 dir, const float length, const float width, F &&f) {
                const glm::vec2 across(-dir.y, dir.x);
                const glm::vec2 corners[4] = {origin - across * width, origin + across * width,
                                              origin + dir * length - across * width, origin + dir * length + across * width};
                glm::vec2 lo(1e9f), hi(-1e9f);
                for (const auto &c: corners) {
                    lo = glm::min(lo, c);
                    hi = glm::max(hi, c);
                }
                const float fs = static_cast<float>(size);
                const int32_t x0 = static_cast<int32_t>(std::floor(lo.x * fs)) - 1, x1 = static_cast<int32_t>(std::ceil(hi.x * fs)) + 1;
                const int32_t y0 = static_cast<int32_t>(std::floor(lo.y * fs)) - 1, y1 = static_cast<int32_t>(std::ceil(hi.y * fs)) + 1;
                for (int32_t y = y0; y <= y1; ++y) {
                    for (int32_t x = x0; x <= x1; ++x) {
                        if (!tile && (x < 0 || y < 0 || x >= size || y >= size)) continue;
                        const glm::vec2 q = (glm::vec2(static_cast<float>(x), static_cast<float>(y)) + 0.5f) / fs - origin;
                        const float s = glm::dot(q, dir), t = glm::dot(q, across);
                        if (s < 0 || s > length || std::abs(t) > width) continue;
                        f(index(x, y), s, t);
                    }
                }
            }
        };

        /** Draws one leaf (LeafTwig) from the foot of its stalk on. tone: factor on its colour, level: its height, colours of the texels: dilated later. */
        void drawLeaf(Canvas &c, const LeafShape shape, const LeafCell cell, const glm::vec2 base, const glm::vec2 dir, const float length,
                      const glm::vec3 tone, const float level) {
            const glm::vec2 across(-dir.y, dir.x);
            c.stamp(base, dir, length, length * leafHalfWidth(shape), [&](const int32_t i, const float s, const float t) {
                const LeafSample leaf = leafSample(shape, cell, s / length, t / length);
                if (leaf.coverage <= 0.0f || (leaf.coverage < 0.5f && leaf.coverage <= c.alpha[i])) return;
                c.albedo[i] = leaf.color * tone;
                c.height[i] = level + leaf.height;
                c.rough[i] = leaf.roughness;
                c.alpha[i] = std::max(c.alpha[i], leaf.coverage);

                // the two halves tilt apart along the midrib
                c.normalExtra[i] = across * (t > 0 ? leaf.fold.x : -leaf.fold.x) - dir * leaf.fold.y;
            });
        }

        void drawLine(Canvas &c, const glm::vec2 a, const glm::vec2 b, const float width, const glm::vec3 color,
                      const float height, const float rough) {
            const glm::vec2 d = b - a;
            const float len = glm::length(d);
            if (len < 1e-6f) return;
            c.stamp(a, d / len, len, width, [&](const int32_t i, float, const float t) {
                const float k = 1.0f - std::abs(t) / width;
                if (height * k + 0.0001f < c.height[i] && c.alpha[i] > 0.5f) return;
                c.albedo[i] = color * (0.85f + 0.15f * k);
                c.height[i] = std::max(c.height[i], height * (0.6f + 0.4f * k));
                c.rough[i] = rough;
                c.alpha[i] = 1.0f;
                const glm::vec2 across(-d.y / len, d.x / len);
                c.normalExtra[i] = across * (t / width) * 0.5f;
            });
        }

        // ---------------- layers ----------------

        void stampPebbles(Canvas &c, const int32_t count, const float minR, const float maxR, const uint32_t seed,
                          const glm::vec3 tintA, const glm::vec3 tintB, const float lift) {
            Rng rng{seed};
            for (int32_t k = 0; k < count; ++k) {
                const glm::vec2 centre(rng.next(), rng.next());
                const float r = rng.range(minR, maxR);
                const float elong = rng.range(0.6f, 1.0f);
                const float a = rng.range(0, 2 * PI);
                const glm::vec2 dir(std::cos(a), std::sin(a));
                const glm::vec3 col = mix3(tintA, tintB, rng.next()) * rng.range(0.8f, 1.15f);
                c.stamp(centre - dir * r, dir, 2 * r, r * elong, [&](const int32_t i, const float s, const float t) {
                    const float x = (s - r) / r, y = t / (r * elong);
                    const float d2 = x * x + y * y;
                    if (d2 > 1) return;
                    const float dome = std::sqrt(1 - d2);
                    const float h = lift + 0.25f * dome * r / maxR;
                    if (h < c.height[i]) return;
                    c.height[i] = h;
                    c.albedo[i] = col * (0.75f + 0.3f * dome);
                    c.rough[i] = 0.6f;
                });
            }
        }

        /** Salt crust: plates of about half a metre with pressed-up rims. */
        void bakeSalt(Canvas &c) {
            c.forEach([&](const int32_t i, const float u, const float v) {
                const Cell plate = worley(u + 0.05f * fbm(u, v, 5, 3, 91u), v + 0.05f * fbm(u, v, 5, 3, 92u), 5, 93u);
                const float edge = plate.f2 - plate.f1;
                const float rim = 1.0f - smooth(0.0f, 0.09f, edge);
                const float grain = gnoise(u, v, 180, 94u);
                c.height[i] = 0.42f + 0.05f * fbm(u, v, 9, 4, 95u) + 0.4f * rim * (0.6f + 0.4f * gnoise(u, v, 40, 96u)) + 0.02f * grain;
                const float dust = smooth(0.1f, 0.5f, fbm(u, v, 4, 4, 97u));
                c.albedo[i] = mix3(glm::vec3(0.84f, 0.83f, 0.80f), glm::vec3(0.72f, 0.67f, 0.58f), 0.5f * dust * (1.0f - rim)) * (0.95f + 0.06f * grain);
                c.rough[i] = 0.62f + 0.15f * dust;
            });
        }

        /** Cushions of moss: fine stems, higher in the middle of each cushion. */
        void bakeMoss(Canvas &c) {
            c.forEach([&](const int32_t i, const float u, const float v) {
                const Cell cushion = worley(u + 0.04f * fbm(u, v, 6, 3, 111u), v + 0.04f * fbm(u, v, 6, 3, 112u), 7, 113u);
                const float dome = 1.0f - smooth(0.0f, 0.9f, cushion.f1);
                const float stems = 0.5f + 0.5f * gnoise(u, v, 110, 114u);
                const float fine = 0.5f + 0.5f * gnoise(u, v, 220, 115u);
                c.height[i] = 0.2f + 0.5f * dome + 0.16f * stems + 0.08f * fine;
                const float hue = static_cast<float>(cushion.id & 0xFF) / 255.0f;
                const glm::vec3 green = mix3(glm::vec3(0.12f, 0.20f, 0.04f), glm::vec3(0.27f, 0.32f, 0.07f), hue);
                c.albedo[i] = green * (0.45f + 0.5f * dome + 0.45f * stems * fine);
                c.rough[i] = 0.95f;
            });
        }

        void bakeBark(Canvas &c) {
            c.forEach([&](const int32_t i, const float u, const float v) {
                // u: around the trunk, v: up. Corky ridges between vertical fissures (anisotropic noise, warped)
                const float warp = gnoise2(u, v, 4, 2, 71u) * 0.06f;
                const float a = gnoise2(u + warp, v, 10, 2, 72u);
                const float b = gnoise2(u + warp * 1.6f, v, 22, 4, 73u);
                const float fissure = smooth(0.0f, 0.35f, std::abs(a));
                const float fine = smooth(0.0f, 0.3f, std::abs(b));
                const float plates = fbm(u, v, 6, 4, 74u);
                // sparse horizontal breaks across the ridges
                const float breaks = smooth(0.93f, 0.99f, 1.0f - std::abs(gnoise2(u, v, 6, 26, 75u))) *
                                     smooth(0.0f, 0.4f, gnoise2(u, v, 12, 8, 78u));
                c.height[i] = std::clamp(0.15f + 0.55f * fissure + 0.2f * fine * fissure + 0.12f * plates - 0.25f * breaks,
                                         0.0f, 1.0f);
                glm::vec3 base = mix3(glm::vec3(0.16f, 0.13f, 0.11f), glm::vec3(0.40f, 0.36f, 0.31f), smooth(0.15f, 0.75f, c.height[i]));
                const float lichen = smooth(0.5f, 0.7f, fbm(u, v, 4, 3, 76u));
                base = mix3(base, glm::vec3(0.40f, 0.44f, 0.33f), lichen * 0.45f * smooth(0.4f, 0.7f, c.height[i]));
                c.albedo[i] = base * (0.92f + 0.12f * gnoise(u, v, 96, 77u));
                c.rough[i] = 0.88f;
            });
        }

        /**
         * White bark of a birch, 1 m around the trunk (u) and 2 m up (v): faint bands, paper that peels off in strips with
         * the pale orange layer below, and lenticels, short dark lines around the trunk. The large black scars would show the
         * repetition of the tile, birchScar (vegetation.frag) draws them.
         */
        void bakeBirchBark(Canvas &c) {
            c.forEach([&](const int32_t i, const float u, const float v) {
                const float waver = v + 0.004f * gnoise2(u, v, 5, 10, 131u);
                const float bands = 0.6f * gnoise2(u, waver, 3, 40, 132u) + 0.4f * gnoise2(u, waver, 6, 130, 133u);
                const float grain = gnoise2(u, waver, 24, 260, 134u);
                const float stain = smooth(0.05f, 0.6f, fbm(u, v, 5, 4, 135u));

                // strips where the outermost paper is gone
                const float strip = gnoise2(u, waver, 5, 44, 136u) + 0.22f * gnoise2(u, v, 22, 120, 137u);
                const float bare = smooth(0.56f, 0.59f, strip);
                const float rim = smooth(0.50f, 0.56f, strip) * (1.0f - bare);
                glm::vec3 paper = mix3(glm::vec3(0.80f, 0.79f, 0.76f), glm::vec3(0.62f, 0.60f, 0.57f), 0.5f + 0.5f * bands);
                paper = mix3(paper, glm::vec3(0.55f, 0.54f, 0.50f), 0.45f * stain);
                c.albedo[i] = mix3(paper, glm::vec3(0.66f, 0.50f, 0.38f), 0.75f * bare) * (1.0f + 0.12f * rim) * (0.96f + 0.08f * grain);
                c.height[i] = 0.55f + 0.05f * bands + 0.03f * grain + 0.10f * rim - 0.12f * bare;
                c.rough[i] = 0.62f + 0.12f * bare;
            });
            Rng rng{138u};
            for (int32_t k = 0; k < 520; ++k) {
                const glm::vec2 at(rng.next(), rng.next());

                // many short ones, few long ones; v covers twice the length of u
                const float size = rng.next();
                const float length = 0.010f + 0.055f * size * size * size;
                const float width = rng.range(0.0009f, 0.0019f) * (0.7f + 0.8f * size);
                const float dark = rng.range(0.55f, 0.95f);
                c.stamp(at, glm::vec2(1, 0), length, 2.0f * width, [&](const int32_t i, const float s, const float t) {
                    const float x = 2.0f * s / length - 1.0f;
                    const float reach = width * std::sqrt(std::max(1.0f - x * x, 0.0f)) * (0.85f + 0.45f * gnoise(at.x + s, at.y + t * 0.3f, 90, 139u));
                    const float inside = 1.0f - smooth(0.6f * reach, 1.3f * reach + 1e-5f, std::abs(t));
                    c.albedo[i] = mix3(c.albedo[i], glm::vec3(0.10f, 0.08f, 0.07f), dark * inside);
                    c.height[i] += 0.10f * inside * (1.0f - std::abs(t) / std::max(reach, 1e-5f));
                    c.rough[i] = c.rough[i] + (0.9f - c.rough[i]) * inside;
                });
            }
        }

        // m: a leaf card of a cherry (buildLeaves), its layer holds two by two of them
        constexpr glm::vec2 BLOSSOM_CARD = {0.46f, 0.61f};

        /** An empty layer for leaves. */
        void clearLeaves(Canvas &c) {
            std::ranges::fill(c.alpha, 0.0f);
            std::ranges::fill(c.height, 0.0f);
            std::ranges::fill(c.rough, 0.6f);
        }

        /** Gives the empty texels the mean colour of the leaves, so that the mips do not darken the rims. */
        void dilateLeaves(Canvas &c) {
            glm::vec3 mean(0);
            float count = 0;
            for (int32_t i = 0; i < c.size * c.size; ++i) {
                if (c.alpha[i] > 0.5f) {
                    mean += c.albedo[i];
                    count += 1;
                }
            }
            mean /= std::max(count, 1.0f);
            for (int32_t i = 0; i < c.size * c.size; ++i) {
                if (c.alpha[i] < 0.5f) c.albedo[i] = mean;
            }
        }

        /** A twig with its leaves (twigLayout), seen from above. */
        void bakeLeafCard(Canvas &c, const LeafShape shape) {
            clearLeaves(c);
            const TwigLayout twig = twigLayout(shape);
            for (const TwigShoot &shoot: twig.shoots) drawLine(c, shoot.from, shoot.to, shoot.radius, glm::vec3(0.180f, 0.173f, 0.112f), 0.3f, 0.85f);
            for (size_t k = 0; k < twig.leaves.size(); ++k) {
                const TwigLeaf &leaf = twig.leaves[k];
                const float level = 0.35f + 0.5f * static_cast<float>(k) / static_cast<float>(twig.leaves.size());
                drawLeaf(c, shape, leaf.cell, leaf.base, {std::cos(leaf.angle), std::sin(leaf.angle)}, leaf.length,
                         {leaf.tone.x, leaf.tone.y, leaf.tone.y}, level);
            }
            dilateLeaves(c);
        }

        /** The single leaves of two shapes that follow each other, each in the middle of its cell (leafAtlasUv). */
        void bakeLeafAtlas(Canvas &c, const LeafShape first) {
            clearLeaves(c);
            for (const uint32_t next: {0u, 1u}) {
                const auto shape = static_cast<LeafShape>(static_cast<uint32_t>(first) + next);
                for (uint32_t k = 0; k < static_cast<uint32_t>(LeafCell::COUNT); ++k) {
                    const auto cell = static_cast<LeafCell>(k);
                    const glm::vec2 foot = leafAtlasUv(shape, cell, 0.0f, 0.0f);
                    drawLeaf(c, shape, cell, foot, {0, 1}, leafAtlasUv(shape, cell, 1.0f, 0.0f).y - foot.y, glm::vec3(1.0f), 0.0f);
                }
            }
            dilateLeaves(c);
        }

        /** Needles: a dense spray along the twig. needlePlace in plant_snow.glsl knows this twig and the lengths. */
        void bakeNeedles(Canvas &c) {
            clearLeaves(c);
            Rng rng{82u};
            constexpr int32_t POINTS = 12;
            const auto twigPoint = [](const int32_t k) {
                const float t = static_cast<float>(k) / POINTS;
                return glm::vec2(0.5f + 0.05f * std::sin(t * 3.0f), 0.02f + t * 0.9f);
            };
            for (int32_t k = 0; k < POINTS; ++k) drawLine(c, twigPoint(k), twigPoint(k + 1), 0.006f, glm::vec3(0.180f, 0.173f, 0.112f), 0.3f, 0.85f);
            for (int32_t k = 0; k < 260; ++k) {
                const float t = rng.range(0.03f, 0.98f);
                const float side = rng.next() < 0.5f ? 1.0f : -1.0f;
                const float ang = PI * 0.5f - side * rng.range(0.6f, 1.2f);
                const int32_t piece = std::min(static_cast<int32_t>(t * POINTS), POINTS - 1);
                const glm::vec2 a = twigPoint(piece) + (twigPoint(piece + 1) - twigPoint(piece)) * (t * POINTS - static_cast<float>(piece));
                const float len = rng.range(0.12f, 0.2f) * (1.0f - 0.35f * t);
                const glm::vec3 col = glm::vec3(0.10f, 0.22f, 0.10f) * rng.range(0.75f, 1.35f);
                drawLine(c, a, a + glm::vec2(std::cos(ang), std::sin(ang)) * len, 0.0035f, col, 0.4f + rng.next() * 0.5f, 0.5f);
            }
            dilateLeaves(c);
        }

        /** Calls f(i, q) for the texels around a place of a card of blossoms: q from there, in m, v up. corner: of the card in the layer. */
        template<typename F>
        void aroundBlossom(Canvas &c, const glm::vec2 corner, const glm::vec2 at, const float reach, F &&f) {
            const glm::vec2 wide = reach / (BLOSSOM_CARD * 2.0f), origin = corner + 0.5f * at / BLOSSOM_CARD;
            c.stamp(origin - glm::vec2(wide.x, 0), {1, 0}, 2.0f * wide.x, wide.y, [&](const int32_t i, const float s, const float t) {
                f(i, glm::vec2(s - wide.x, t) * 2.0f * BLOSSOM_CARD);
            });
        }

        /** A flower of a cherry of this radius (m). away: where it looks to, beside the eye, and how far: 0 .. 1; behind: seen from its stalk. */
        void drawCherryBlossom(Canvas &c, Rng &rng, const glm::vec2 corner, const glm::vec2 at, const float radius, const glm::vec2 away, const bool behind,
                               const float level) {
            constexpr uint32_t PETALS = 5, STAMENS = 15;
            const float turn = rng.range(0, 2 * PI), lean = glm::length(away), narrow = 1.0f - 0.62f * lean, light = rng.range(0.90f, 1.06f), pink = rng.next();
            const glm::vec2 way = away / std::max(lean, 1e-4f);
            std::array<float, PETALS> length, shade;
            std::array<glm::vec2, STAMENS> anthers;
            for (float &x: length) x = rng.range(0.86f, 1.0f);
            for (float &x: shade) x = rng.range(0.93f, 1.04f);
            for (uint32_t k = 0; k < STAMENS; ++k) {
                const float a = 2 * PI * (static_cast<float>(k) + rng.range(-0.4f, 0.4f)) / STAMENS;
                anthers[k] = rng.range(0.24f, 0.46f) * glm::vec2(std::cos(a), std::sin(a));
            }
            aroundBlossom(c, corner, at, 1.05f * radius, [&](const int32_t i, const glm::vec2 q) {
                // round where the flower faces the eye; the heart of one that looks aside lies deeper
                glm::vec2 p = (q + way * (glm::dot(q, way) * (1.0f / narrow - 1.0f))) / radius;
                p += way * (0.35f * lean * std::max(1.0f - glm::dot(p, p), 0.0f));
                const float r = glm::length(p), place = (std::atan2(p.y, p.x) + turn) / (2 * PI) * PETALS + 2 * PETALS;
                const auto petal = static_cast<uint32_t>(place) % PETALS;
                const float side = 2.0f * (place - std::floor(place)) - 1.0f, off = std::abs(side);

                // broad toward the rim, with a notch in the middle of it
                const float reach = length[petal] * (1.0f - 0.34f * off * off * off * off - 0.13f * smooth(0.22f, 0.0f, off)) * smooth(1.02f, 0.90f, off * (1.15f - 0.25f * std::min(r * 1.6f, 1.0f)));
                const float covered = 1.0f - smooth(-0.045f, 0.045f, r - std::max(reach, 0.20f));
                if (covered <= 0.0f || (covered < 0.5f && covered <= c.alpha[i])) return;
                const float vein = 0.5f + 0.5f * std::cos(side * 19.0f);
                glm::vec3 color = mix3(mix3({0.80f, 0.44f, 0.55f}, {0.84f, 0.55f, 0.64f}, pink), mix3({0.90f, 0.75f, 0.80f}, {0.93f, 0.85f, 0.86f}, pink), smooth(0.12f, 0.70f, r));
                color *= light * shade[petal] * (1.0f - 0.07f * vein * smooth(0.9f, 0.3f, r)) * (1.0f - 0.24f * smooth(0.72f, 1.0f, off));
                float height = level + 0.035f * r - 0.02f * smooth(0.7f, 1.0f, off);
                glm::vec2 tilt = p / std::max(r, 1e-3f) * (-0.45f * r) + glm::vec2(-p.y, p.x) * (0.35f * side) + away * 0.7f;
                float rough = 0.6f;
                if (behind) {
                    // the calyx with five sepals on its stalk
                    tilt = away * 0.7f - tilt * 0.6f;
                    const float star = 0.17f + 0.30f * std::pow(1.0f - off, 1.5f);
                    color = mix3(color * 0.94f, glm::vec3(0.34f, 0.15f, 0.13f) * (0.8f + 0.4f * off), 1.0f - smooth(star - 0.04f, star + 0.04f, r));
                } else {
                    color = mix3(color, {0.52f, 0.17f, 0.22f}, 0.85f * (1.0f - smooth(0.06f, 0.17f, r)));
                    for (const glm::vec2 &a: anthers) {
                        const float along = std::clamp(glm::dot(p, a) / glm::dot(a, a), 0.0f, 1.0f);
                        const float thread = 1.0f - smooth(0.012f, 0.032f, glm::length(p - a * along)), head = 1.0f - smooth(0.030f, 0.055f, glm::length(p - a));
                        color = mix3(mix3(color, {0.88f, 0.72f, 0.74f}, 0.65f * thread), {0.74f, 0.52f, 0.16f}, head);
                        height += 0.012f * std::max(head, 0.5f * thread);
                    }
                }
                c.albedo[i] = color;
                c.height[i] = height;
                c.rough[i] = rough;
                c.alpha[i] = std::max(c.alpha[i], covered);
                c.normalExtra[i] = tilt;
            });
        }

        /** A bud that has not opened yet: a drop, its tip toward way. */
        void drawBud(Canvas &c, Rng &rng, const glm::vec2 corner, const glm::vec2 at, const float radius, const glm::vec2 way, const float level) {
            const glm::vec3 rose = mix3({0.74f, 0.28f, 0.42f}, {0.84f, 0.52f, 0.62f}, rng.next());
            aroundBlossom(c, corner, at, 1.7f * radius, [&](const int32_t i, const glm::vec2 q) {
                const float s = glm::dot(q, way) / (1.5f * radius), t = glm::dot(q, glm::vec2(-way.y, way.x)) / radius;
                const float r = std::hypot(s, t * (1.0f + 0.35f * s));
                if (r > 1.0f) return;
                c.albedo[i] = mix3({0.34f, 0.15f, 0.13f}, rose * (0.75f + 0.35f * (0.5f + 0.5f * s)), smooth(-0.55f, -0.25f, s));
                c.height[i] = level + 0.05f * std::sqrt(1.0f - r * r);
                c.alpha[i] = 1.0f;
                c.rough[i] = 0.55f;
                c.normalExtra[i] = glm::vec2(-way.y, way.x) * (0.7f * t) + way * (0.5f * s);
            });
        }

        /** Four twigs of a cherry in flower (blossomUv in leaf_kind.glsl): umbels with long stalks, buds toward the ends, empty wood in between. */
        void bakeBlossoms(Canvas &c) {
            clearLeaves(c);
            for (uint32_t cell = 0; cell < 4; ++cell) {
                Rng rng{951u + 77u * cell};
                const glm::vec2 corner = 0.5f * glm::vec2(cell % 2, cell / 2);
                const auto line = [&](const glm::vec2 a, const glm::vec2 b, const float width, const glm::vec3 color, const float level) {
                    drawLine(c, corner + 0.5f * a / BLOSSOM_CARD, corner + 0.5f * b / BLOSSOM_CARD, width, color, level, 0.8f);
                };

                struct Umbel {
                    glm::vec2 at, way;
                    float along;
                };
                std::vector<Umbel> umbels;
                std::vector<glm::vec2> trunk;
                const auto shoot = [&](const glm::vec2 from, const float angle, const float length, const float first, const float width) {
                    constexpr uint32_t PIECES = 7;
                    float heading = angle;
                    glm::vec2 at = from;
                    const float curl = rng.range(-0.06f, 0.06f);
                    float next = first;
                    const auto fits = [](const glm::vec2 p) { return p.x > 0.02f && p.x < BLOSSOM_CARD.x - 0.02f && p.y > 0.0f && p.y < BLOSSOM_CARD.y - 0.02f; };
                    for (uint32_t k = 0; k < PIECES && fits(at); ++k) {
                        trunk.push_back(at);
                        heading += curl + rng.range(-0.13f, 0.13f);
                        const glm::vec2 way = {std::cos(heading), std::sin(heading)}, to = at + way * (length / PIECES);
                        if (!fits(to)) break;
                        line(at, to, width * (1.0f - 0.08f * static_cast<float>(k)), {0.150f, 0.118f, 0.100f}, 0.20f);
                        const float begin = static_cast<float>(k) * length / PIECES;
                        while (next < begin + length / PIECES) {
                            const float side = rng.next() < 0.5f ? 1.0f : -1.0f, off = side * rng.range(0.5f, 1.5f);
                            const glm::vec2 place = at + way * (next - begin);
                            umbels.push_back({place, {std::cos(heading + off), std::sin(heading + off)}, next / length});
                            next += rng.next() < 0.16f ? rng.range(0.050f, 0.075f) : rng.range(0.014f, 0.030f);
                        }
                        at = to;
                    }
                };
                const glm::vec2 foot = {0.5f * BLOSSOM_CARD.x, 0.012f};
                const float trend = 0.5f * PI + rng.range(-0.10f, 0.10f);
                shoot(foot, trend, 0.53f, 0.05f, 0.0034f);
                const std::vector<glm::vec2> stem = trunk;
                const uint32_t sides = 11 + cell % 2;
                float hand = cell % 2 ? 1.0f : -1.0f;
                for (uint32_t k = 0; k < sides; ++k, hand = -hand) {
                    const float up = 0.8f + 4.9f * (static_cast<float>(k) + rng.range(0.0f, 0.7f)) / static_cast<float>(sides);
                    const size_t piece = std::min(static_cast<size_t>(up), stem.size() - 2);
                    const float length = rng.range(0.16f, 0.27f) * (1.10f - 0.06f * up);
                    shoot(glm::mix(stem[piece], stem[piece + 1], std::min(up - static_cast<float>(piece), 1.0f)), trend + hand * rng.range(0.60f, 1.15f), length, 0.040f, 0.0022f);
                }

                // the stalks first: the flowers lie on them
                struct Flower {
                    glm::vec2 at, away;
                    float radius, level;
                    bool bud, behind;
                };
                std::vector<Flower> flowers;
                for (const Umbel &u: umbels) {
                    const uint32_t count = 3 + static_cast<uint32_t>(rng.next() * 3.9f);
                    const float open = rng.range(0.75f, 1.12f);
                    for (uint32_t k = 0; k < count; ++k) {
                        const float turn = rng.range(-1.9f, 1.9f), far = rng.range(0.010f, 0.036f);
                        const glm::vec2 way = glm::mat2(std::cos(turn), std::sin(turn), -std::sin(turn), std::cos(turn)) * u.way, at = u.at + way * far;
                        const bool bud = rng.next() < 0.10f + 0.30f * u.along * u.along;
                        const float radius = bud ? rng.range(0.0042f, 0.0065f) : open * rng.range(0.0170f, 0.0225f);
                        const glm::vec2 border = glm::vec2(1.5f * radius + 0.012f);
                        if (glm::any(glm::lessThan(at, border)) || glm::any(glm::greaterThan(at, BLOSSOM_CARD - border))) continue;
                        line(u.at, at, 0.0015f, {0.34f, 0.27f, 0.13f}, 0.24f);
                        flowers.push_back({at, way * rng.range(0.05f, 1.0f), radius, 0.28f + 0.30f * rng.next(), bud, !bud && rng.next() < 0.16f});
                    }
                }
                std::ranges::sort(flowers, {}, &Flower::level);
                for (const Flower &f: flowers) {
                    if (f.bud) {
                        drawBud(c, rng, corner, f.at, f.radius, glm::normalize(f.away), f.level);
                    } else {
                        drawCherryBlossom(c, rng, corner, f.at, f.radius, f.away, f.behind, f.level);
                    }
                }
            }
            dilateLeaves(c);
        }

        // ---------------- encode ----------------

        uint8_t toSrgb8(const float linear) {
            const float l = std::clamp(linear, 0.0f, 1.0f);
            const float s = l <= 0.0031308f ? l * 12.92f : 1.055f * std::pow(l, 1.0f / 2.4f) - 0.055f;
            return static_cast<uint8_t>(std::lround(s * 255.0f));
        }

        uint8_t toUnorm8(const float v) { return static_cast<uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); }

        void encode(const Canvas &c, const float normalStrength, std::byte *albedoOut, std::byte *surfaceOut,
                    const bool leaf) {
            const int32_t s = c.size;
            // cavity AO: height below its blurred neighbourhood
            std::vector<float> blur(s * s);
            const int32_t r = std::max(2, s / 128);
            for (int32_t y = 0; y < s; ++y) {
                for (int32_t x = 0; x < s; ++x) {
                    float sum = 0;
                    int32_t n = 0;
                    for (int32_t dy = -r; dy <= r; dy += r) {
                        for (int32_t dx = -r; dx <= r; dx += r) {
                            sum += c.height[c.index(x + dx, y + dy)];
                            ++n;
                        }
                    }
                    blur[y * s + x] = sum / static_cast<float>(n);
                }
            }
            for (int32_t y = 0; y < s; ++y) {
                for (int32_t x = 0; x < s; ++x) {
                    const int32_t i = y * s + x;
                    const float dx = c.height[c.index(x + 1, y)] - c.height[c.index(x - 1, y)];
                    const float dy = c.height[c.index(x, y + 1)] - c.height[c.index(x, y - 1)];
                    glm::vec3 n = glm::normalize(glm::vec3(-dx * normalStrength + c.normalExtra[i].x,
                                                           -dy * normalStrength + c.normalExtra[i].y, 1.0f));
                    const float ao = std::clamp(1.0f - 2.5f * std::max(0.0f, blur[i] - c.height[i]), 0.35f, 1.0f) * c.ao[i];
                    albedoOut[i * 4 + 0] = std::byte(toSrgb8(c.albedo[i].r));
                    albedoOut[i * 4 + 1] = std::byte(toSrgb8(c.albedo[i].g));
                    albedoOut[i * 4 + 2] = std::byte(toSrgb8(c.albedo[i].b));
                    albedoOut[i * 4 + 3] = std::byte(toUnorm8(leaf ? c.alpha[i] : c.height[i]));
                    surfaceOut[i * 4 + 0] = std::byte(toUnorm8(0.5f + 0.5f * n.x));
                    surfaceOut[i * 4 + 1] = std::byte(toUnorm8(0.5f + 0.5f * n.y));
                    surfaceOut[i * 4 + 2] = std::byte(toUnorm8(c.rough[i]));
                    surfaceOut[i * 4 + 3] = std::byte(toUnorm8(ao));
                }
            }
        }

        float unormAt(const std::byte *texels, const size_t at) { return static_cast<float>(std::to_integer<uint8_t>(texels[at])) / 255.0f; }

        /** How far the ground rises per m along u and v, from the two stored parts of its normal. */
        glm::vec2 riseOf(const std::byte *texel) {
            const glm::vec2 n = 2.0f * glm::vec2(unormAt(texel, 0), unormAt(texel, 1)) - 1.0f;
            return -n / std::sqrt(std::max(1.0f - glm::dot(n, n), 0.04f));
        }

        void storeRise(const glm::vec2 rise, std::byte *texel) {
            const glm::vec3 n = glm::normalize(glm::vec3(-rise, 1.0f));
            texel[0] = std::byte(toUnorm8(0.5f + 0.5f * n.x));
            texel[1] = std::byte(toUnorm8(0.5f + 0.5f * n.y));
        }

        /** Ripples of the sand, 0 .. 1: their crests run along u. */
        float ripples(const float u, const float v) {
            // 15 cm from one crest to the next
            constexpr float COUNT = 15;
            const float bend = 0.75f * gnoise(u, v, 3, 301u) + 0.30f * gnoise(u, v, 8, 302u);
            const float phase = 2.0f * PI * (COUNT * v + bend);

            // the side away from the wind is steeper
            const float wave = 0.5f + 0.5f * std::sin(phase + 0.45f * std::sin(phase));
            return wave * (0.72f + 0.28f * gnoise(u, v, 4, 303u));
        }
    } // namespace

    void bakeMaterial(const uint32_t layer, const uint32_t size, std::byte *albedo, std::byte *surface) {
        const bool leaf = (layer >= MaterialLayer::LEAF_BROAD && layer <= MaterialLayer::NEEDLES) || layer >= MaterialLayer::LEAF_CARDS;
        Canvas c(static_cast<int32_t>(size), !leaf);
        float strength;
        switch (layer) {
            case MaterialLayer::BARK: bakeBark(c); strength = 9.0f; break;
            case MaterialLayer::BIRCH_BARK: bakeBirchBark(c); strength = 5.0f; break;
            case MaterialLayer::SALT: bakeSalt(c); strength = 6.0f; break;
            case MaterialLayer::MOSS: bakeMoss(c); strength = 8.0f; break;
            case MaterialLayer::NEEDLES: bakeNeedles(c); strength = 4.0f; break;
            case MaterialLayer::LEAF_BROAD: bakeLeafCard(c, LeafShape::OVATE); strength = 4.0f; break;
            case MaterialLayer::LEAF_SMALL: bakeLeafCard(c, LeafShape::SMALL); strength = 4.0f; break;
            case MaterialLayer::BLOSSOMS: bakeBlossoms(c); strength = 2.5f; break;
            default:
                if (layer < MaterialLayer::LEAF_ATLAS) {
                    bakeLeafCard(c, static_cast<LeafShape>(static_cast<uint32_t>(LeafShape::OAK) + layer - MaterialLayer::LEAF_CARDS));
                    strength = 4.0f;
                } else {
                    // twice as many texels per leaf as on a card
                    bakeLeafAtlas(c, static_cast<LeafShape>(2 * (layer - MaterialLayer::LEAF_ATLAS)));
                    strength = 8.0f;
                }
                break;
        }
        encode(c, strength * static_cast<float>(size) / 512.0f, albedo, surface, leaf);
    }

    void rippleSand(const uint32_t size, std::byte *albedo, std::byte *surface) {
        // m: side of the picture and depth of its relief (materials.glsl), height of the ripples
        constexpr float SIDE = 64.0f / 28.0f, DEPTH = 0.03f, HIGH = 0.016f;

        // what is left of the relief and of the shine of the scan
        constexpr float RELIEF = 0.45f, SHINE = 0.3f;
        const float texel = 1.0f / static_cast<float>(size);
        for (uint32_t y = 0; y < size; ++y) {
            for (uint32_t x = 0; x < size; ++x) {
                const size_t at = (static_cast<size_t>(y) * size + x) * 4;
                const float u = (static_cast<float>(x) + 0.5f) * texel, v = (static_cast<float>(y) + 0.5f) * texel;
                const glm::vec2 rise = glm::vec2(ripples(u + texel, v) - ripples(u - texel, v), ripples(u, v + texel) - ripples(u, v - texel)) *
                                       (HIGH / (2.0f * texel * SIDE));
                storeRise(RELIEF * riseOf(surface + at) + rise, surface + at);
                surface[at + 2] = std::byte(toUnorm8(1.0f - SHINE * (1.0f - unormAt(surface, at + 2))));
                albedo[at + 3] = std::byte(toUnorm8(RELIEF * unormAt(albedo, at + 3) + HIGH / DEPTH * ripples(u, v)));
            }
        }
    }

    void mixCinders(const uint32_t size, std::byte *albedo, std::byte *surface, const std::byte *gravel, const std::byte *gravelSurface) {
        // m: depth of the mixture and of the two scans, the stones being smaller here than where they were taken
        constexpr float DEPTH = 0.09f, LAVA_DEPTH = 0.075f, GRAVEL_DEPTH = 0.034f;
        const size_t texels = static_cast<size_t>(size) * size;

        // both equally bright on average: the tint of the ground gives the colour
        std::array<float, 2> light = {};
        for (size_t i = 0; i < texels; ++i) {
            for (size_t c = 0; c < 3; ++c) {
                light[0] += unormAt(albedo, i * 4 + c) / static_cast<float>(texels);
                light[1] += unormAt(gravel, i * 4 + c) / static_cast<float>(texels);
            }
        }
        constexpr float MEAN = 0.40f;
        for (uint32_t y = 0; y < size; ++y) {
            for (uint32_t x = 0; x < size; ++x) {
                const size_t at = (static_cast<size_t>(y) * size + x) * 4;

                // mean of the 2 x 2 texels of the stones that fall on this one
                std::array<float, 4> stone = {}, stoneSurface = {};
                for (uint32_t k = 0; k < 4; ++k) {
                    const size_t from = (static_cast<size_t>((y * 2 + k / 2) % size) * size + (x * 2 + k % 2) % size) * 4;
                    for (size_t c = 0; c < 4; ++c) {
                        stone[c] += 0.25f * unormAt(gravel, from + c);
                        stoneSurface[c] += 0.25f * unormAt(gravelSurface, from + c);
                    }
                }
                std::array<std::byte, 4> stoneTexel = {};
                for (size_t c = 0; c < 4; ++c) stoneTexel[c] = std::byte(toUnorm8(stoneSurface[c]));

                // m: the pockets are filled up to a level, the lava stands out of it
                const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(size), v = (static_cast<float>(y) + 0.5f) / static_cast<float>(size);
                const float lava = LAVA_DEPTH * unormAt(albedo, at + 3);
                const float filled = 0.018f + 0.075f * fbm(u, v, 3, 3, 311u) + GRAVEL_DEPTH * stone[3];
                const float share = smooth(-0.004f, 0.004f, filled - lava);
                for (size_t c = 0; c < 3; ++c) {
                    const float rock = unormAt(albedo, at + c) * 3.0f * MEAN / light[0], pebble = stone[c] * 3.0f * MEAN / light[1];
                    albedo[at + c] = std::byte(toUnorm8(rock + (pebble - rock) * share));
                }
                albedo[at + 3] = std::byte(toUnorm8((lava + (filled - lava) * share) / DEPTH));
                const glm::vec2 rise = riseOf(surface + at);
                storeRise(rise + (riseOf(stoneTexel.data()) - rise) * share, surface + at);
                for (size_t c = 2; c < 4; ++c) {
                    const float own = unormAt(surface, at + c);
                    surface[at + c] = std::byte(toUnorm8(own + (stoneSurface[c] - own) * share));
                }
            }
        }
    }
} // namespace merutilm::biome
