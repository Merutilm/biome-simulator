//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-27.
//

#include "MaterialBake.hpp"

#include <atomic>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <thread>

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

        int wrap(const int i, const int period) { return ((i % period) + period) % period; }

        /** Gradient noise, period `period` lattice cells across the unit square; result about [-1, 1]. */
        float gnoise(const float u, const float v, const int period, const uint32_t seed) {
            const float x = u * static_cast<float>(period), y = v * static_cast<float>(period);
            const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
            const float fx = x - static_cast<float>(ix), fy = y - static_cast<float>(iy);
            const auto grad = [&](const int cx, const int cy, const float dx, const float dy) {
                const float a = hashFloat(wrap(cx, period), wrap(cy, period), seed) * 2.0f * PI;
                return std::cos(a) * dx + std::sin(a) * dy;
            };
            const float n00 = grad(ix, iy, fx, fy), n10 = grad(ix + 1, iy, fx - 1, fy);
            const float n01 = grad(ix, iy + 1, fx, fy - 1), n11 = grad(ix + 1, iy + 1, fx - 1, fy - 1);
            const float sx = fx * fx * fx * (fx * (fx * 6 - 15) + 10), sy = fy * fy * fy * (fy * (fy * 6 - 15) + 10);
            return 1.41f * (n00 + (n10 - n00) * sx + (n01 - n00) * sy + (n00 - n10 - n01 + n11) * sx * sy);
        }

        /** Anisotropic variant: separate lattice periods along u and v (still tileable). */
        float gnoise2(const float u, const float v, const int px, const int py, const uint32_t seed) {
            const float x = u * static_cast<float>(px), y = v * static_cast<float>(py);
            const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
            const float fx = x - static_cast<float>(ix), fy = y - static_cast<float>(iy);
            const auto grad = [&](const int cx, const int cy, const float dx, const float dy) {
                const float a = hashFloat(wrap(cx, px), wrap(cy, py), seed) * 2.0f * PI;
                return std::cos(a) * dx + std::sin(a) * dy;
            };
            const float n00 = grad(ix, iy, fx, fy), n10 = grad(ix + 1, iy, fx - 1, fy);
            const float n01 = grad(ix, iy + 1, fx, fy - 1), n11 = grad(ix + 1, iy + 1, fx - 1, fy - 1);
            const float sx = fx * fx * fx * (fx * (fx * 6 - 15) + 10), sy = fy * fy * fy * (fy * (fy * 6 - 15) + 10);
            return 1.41f * (n00 + (n10 - n00) * sx + (n01 - n00) * sy + (n00 - n10 - n01 + n11) * sx * sy);
        }

        float fbm(const float u, const float v, const int period, const int octaves, const uint32_t seed,
                  const float gain = 0.5f) {
            float sum = 0, amp = 1, norm = 0;
            int p = period;
            for (int o = 0; o < octaves; ++o) {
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
        Cell worley(const float u, const float v, const int period, const uint32_t seed) {
            const float x = u * static_cast<float>(period), y = v * static_cast<float>(period);
            const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
            Cell c{9, 9, 0};
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int cx = wrap(ix + dx, period), cy = wrap(iy + dy, period);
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
            int size;
            bool tile;
            std::vector<glm::vec3> albedo;
            std::vector<float> height, rough, ao, alpha;
            std::vector<glm::vec2> normalExtra; // tangent normal offsets from shapes (leaf folds)

            Canvas(const int s, const bool tiling) :
                size(s), tile(tiling), albedo(s * s, glm::vec3(0)), height(s * s, 0), rough(s * s, 0.9f), ao(s * s, 1),
                alpha(s * s, 1), normalExtra(s * s, glm::vec2(0)) {}

            [[nodiscard]] int index(int x, int y) const {
                if (tile) return wrap(y, size) * size + wrap(x, size);
                x = std::clamp(x, 0, size - 1);
                y = std::clamp(y, 0, size - 1);
                return y * size + x;
            }

            template<typename F>
            void forEach(F &&f) {
                for (int y = 0; y < size; ++y) {
                    for (int x = 0; x < size; ++x) {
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
                const int x0 = static_cast<int>(std::floor(lo.x * fs)) - 1, x1 = static_cast<int>(std::ceil(hi.x * fs)) + 1;
                const int y0 = static_cast<int>(std::floor(lo.y * fs)) - 1, y1 = static_cast<int>(std::ceil(hi.y * fs)) + 1;
                for (int y = y0; y <= y1; ++y) {
                    for (int x = x0; x <= x1; ++x) {
                        if (!tile && (x < 0 || y < 0 || x >= size || y >= size)) continue;
                        const glm::vec2 q = (glm::vec2(static_cast<float>(x), static_cast<float>(y)) + 0.5f) / fs - origin;
                        const float s = glm::dot(q, dir), t = glm::dot(q, across);
                        if (s < 0 || s > length || std::abs(t) > width) continue;
                        f(index(x, y), s, t);
                    }
                }
            }
        };

        // shared leaf drawing: ovate blade with midrib and veins
        struct LeafStyle {
            float widthRatio = 0.42f; // half width / length
            float tipPointiness = 1.0f;
            float veinCount = 7;
        };

        /** Draws one leaf; returns nothing. depth: draw order (later leaves on top). */
        void drawLeaf(Canvas &c, const glm::vec2 base, const glm::vec2 dir, const float length, const LeafStyle &style,
                      const glm::vec3 color, const float layerHeight, const float curl, const bool writeAlpha) {
            const float halfWidth = length * style.widthRatio;
            c.stamp(base, dir, length, halfWidth, [&](const int i, const float s, const float t) {
                const float sn = s / length;
                // ovate outline: widest at ~40 %, pointed tip
                const float outline = halfWidth * std::pow(std::sin(PI * std::pow(sn, 0.8f)), style.tipPointiness) *
                                      (1.0f - 0.15f * sn);
                const float at = std::abs(t);
                if (at > outline) return;
                const float edge = smooth(outline, outline * 0.85f, at); // soft rim for mips
                const float tn = at / std::max(outline, 1e-5f);
                // midrib and veins (running forward from the midrib)
                const float midrib = 1.0f - smooth(0.0f, 0.06f, tn);
                const float veinPhase = sn * style.veinCount - tn * 1.4f;
                const float vein = std::pow(std::max(0.0f, std::cos(veinPhase * 2.0f * PI)), 24.0f) * (1.0f - tn) * 0.7f;
                glm::vec3 col = color * (0.92f + 0.16f * sn) * (1.0f - 0.25f * tn * tn);
                col = mix3(col, color * 1.35f + glm::vec3(0.03f, 0.04f, 0.0f), std::max(midrib * 0.8f, vein * 0.5f));
                if (!writeAlpha || edge > c.alpha[i] || c.alpha[i] < 0.5f) {
                    c.albedo[i] = mix3(c.albedo[i], col, writeAlpha ? 1.0f : edge);
                    const float h = layerHeight + curl * (tn * tn) * 0.5f + midrib * 0.02f - vein * 0.01f;
                    c.height[i] = writeAlpha ? h : std::max(c.height[i], h * edge + c.height[i] * (1 - edge));
                    // fold: the two halves tilt apart along the midrib
                    const glm::vec2 across(-dir.y, dir.x);
                    c.normalExtra[i] = across * (t > 0 ? 1.0f : -1.0f) * (0.22f * (1.0f - tn)) - dir * 0.08f;
                    c.rough[i] = 0.55f + 0.2f * tn;
                    if (writeAlpha) c.alpha[i] = std::max(c.alpha[i], edge);
                }
            });
        }

        void drawLine(Canvas &c, const glm::vec2 a, const glm::vec2 b, const float width, const glm::vec3 color,
                      const float height, const float rough) {
            const glm::vec2 d = b - a;
            const float len = glm::length(d);
            if (len < 1e-6f) return;
            c.stamp(a, d / len, len, width, [&](const int i, float, const float t) {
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

        void bakeRock(Canvas &c) {
            c.forEach([&](const int i, const float u, const float v) {
                const float f = fbm(u, v, 3, 8, 11u, 0.55f);
                const float macro = fbm(u, v, 2, 3, 12u);
                // a few joints (sparse, broken) rather than a crack network
                const Cell plates = worley(u + 0.08f * fbm(u, v, 4, 3, 13u), v + 0.08f * fbm(u, v, 4, 3, 18u), 3, 14u);
                const float joint = (1.0f - smooth(0.0f, 0.035f, plates.f2 - plates.f1)) *
                                    smooth(0.05f, 0.35f, fbm(u, v, 4, 2, 19u));
                const float ridged = 1.0f - std::abs(fbm(u, v, 6, 5, 20u));
                const float grain = gnoise(u, v, 160, 16u);

                // small pits where grains fell out, short cracks between the bumps
                const Cell hole = worley(u, v, 70, 28u);
                const float pit = (1.0f - smooth(0.08f, 0.36f, hole.f1)) * smooth(0.05f, 0.55f, fbm(u, v, 9, 3, 29u));
                const float fissure = (1.0f - smooth(0.0f, 0.05f, std::abs(fbm(u, v, 7, 5, 30u, 0.6f)))) * smooth(0.0f, 0.4f, fbm(u, v, 5, 2, 36u));
                const float plateTilt = static_cast<float>(plates.id & 0xFF) / 255.0f;
                c.height[i] = std::clamp(0.5f + 0.35f * f + 0.18f * ridged * ridged - 0.12f + 0.08f * (plateTilt - 0.5f) -
                                                 0.10f * joint - 0.05f * pit - 0.08f * fissure + 0.025f * grain, 0.0f, 1.0f);
                glm::vec3 base = mix3(glm::vec3(0.30f, 0.29f, 0.27f), glm::vec3(0.47f, 0.44f, 0.40f), 0.5f + 0.5f * f);
                base = mix3(base, glm::vec3(0.42f, 0.33f, 0.25f), smooth(0.2f, 0.6f, macro) * 0.4f); // iron staining
                base *= 0.88f + 0.26f * grain + 0.08f * (plateTilt - 0.5f);
                const float lichen = smooth(0.5f, 0.68f, fbm(u, v, 12, 3, 17u)) * smooth(0.45f, 0.7f, c.height[i]);
                base = mix3(base, glm::vec3(0.52f, 0.52f, 0.40f), lichen * 0.55f);
                base *= 1.0f - 0.2f * joint - 0.25f * std::max(pit, fissure) - 0.25f * smooth(0.45f, 0.2f, c.height[i]);
                c.albedo[i] = base;
                c.rough[i] = 0.72f + 0.15f * (0.5f + 0.5f * grain) - 0.1f * lichen;
            });
        }

        void stampPebbles(Canvas &c, const int count, const float minR, const float maxR, const uint32_t seed,
                          const glm::vec3 tintA, const glm::vec3 tintB, const float lift) {
            Rng rng{seed};
            for (int k = 0; k < count; ++k) {
                const glm::vec2 centre(rng.next(), rng.next());
                const float r = rng.range(minR, maxR);
                const float elong = rng.range(0.6f, 1.0f);
                const float a = rng.range(0, 2 * PI);
                const glm::vec2 dir(std::cos(a), std::sin(a));
                const glm::vec3 col = mix3(tintA, tintB, rng.next()) * rng.range(0.8f, 1.15f);
                c.stamp(centre - dir * r, dir, 2 * r, r * elong, [&](const int i, const float s, const float t) {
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

        void bakeSoil(Canvas &c) {
            c.forEach([&](const int i, const float u, const float v) {
                const float f = fbm(u, v, 6, 6, 21u);
                const float clod = fbm(u, v, 16, 3, 22u);
                const Cell dry = worley(u, v, 9, 23u);
                const float crack = (1.0f - smooth(0.0f, 0.035f, dry.f2 - dry.f1)) * smooth(0.1f, 0.4f, fbm(u, v, 3, 2, 24u));
                c.height[i] = 0.35f + 0.18f * f + 0.08f * clod - 0.2f * crack;
                glm::vec3 base = mix3(glm::vec3(0.21f, 0.16f, 0.11f), glm::vec3(0.33f, 0.26f, 0.18f), 0.5f + 0.5f * f);
                base *= 0.9f + 0.2f * (0.5f + 0.5f * gnoise(u, v, 128, 25u));
                c.albedo[i] = base * (1.0f - 0.45f * crack);
                c.rough[i] = 0.9f;
            });
            stampPebbles(c, 900, 0.004f, 0.012f, 26u, glm::vec3(0.22f, 0.20f, 0.17f), glm::vec3(0.36f, 0.32f, 0.26f), 0.38f);
            stampPebbles(c, 70, 0.012f, 0.03f, 27u, glm::vec3(0.32f, 0.30f, 0.28f), glm::vec3(0.50f, 0.46f, 0.40f), 0.36f);
        }

        void bakeGrassGround(Canvas &c) {
            c.forEach([&](const int i, const float u, const float v) {
                const float f = fbm(u, v, 8, 5, 31u);
                c.height[i] = 0.25f + 0.1f * f;
                c.albedo[i] = mix3(glm::vec3(0.12f, 0.10f, 0.06f), glm::vec3(0.18f, 0.15f, 0.09f), 0.5f + 0.5f * f);
                c.rough[i] = 0.85f;
            });
            Rng rng{32u};
            // fallen / short blades in tufts: green and straw
            for (int k = 0; k < 5200; ++k) {
                const glm::vec2 a(rng.next(), rng.next());
                const float tuft = fbm(a.x, a.y, 10, 2, 33u);
                const float ang = rng.range(0, 2 * PI);
                const float len = rng.range(0.015f, 0.05f) * (1.0f + 0.4f * tuft);
                const glm::vec2 b = a + glm::vec2(std::cos(ang), std::sin(ang)) * len;
                const float straw = smooth(-0.2f, 0.5f, fbm(a.x, a.y, 4, 2, 34u)) * rng.range(0.3f, 1.0f);
                const glm::vec3 green = mix3(glm::vec3(0.10f, 0.20f, 0.05f), glm::vec3(0.20f, 0.30f, 0.08f), rng.next());
                const glm::vec3 col = mix3(green, glm::vec3(0.42f, 0.36f, 0.18f), straw);
                drawLine(c, a, b, rng.range(0.0018f, 0.0035f), col, 0.4f + 0.4f * rng.next(), 0.7f);
            }
            stampPebbles(c, 120, 0.003f, 0.008f, 35u, glm::vec3(0.28f, 0.26f, 0.22f), glm::vec3(0.40f, 0.37f, 0.31f), 0.3f);
        }

        void bakeSand(Canvas &c) {
            c.forEach([&](const int i, const float u, const float v) {
                const float warp = fbm(u, v, 3, 3, 41u);
                const float phase = (v + 0.12f * warp + 0.03f * fbm(u, v, 8, 2, 42u)) * 12.0f;
                const float fr = phase - std::floor(phase);
                const float ripple = fr < 0.7f ? fr / 0.7f : (1.0f - fr) / 0.3f; // gentle stoss, steep lee
                const float grain = gnoise(u, v, 256, 43u);
                c.height[i] = 0.4f + 0.22f * ripple * (0.6f + 0.4f * fbm(u, v, 2, 2, 44u)) + 0.03f * grain;
                glm::vec3 base = mix3(glm::vec3(0.55f, 0.47f, 0.34f), glm::vec3(0.68f, 0.60f, 0.45f), 0.5f + 0.5f * fbm(u, v, 5, 4, 45u));
                // heavy dark mineral grains collect in the troughs
                const float dark = smooth(0.35f, 0.0f, ripple) * smooth(0.2f, 0.7f, grain);
                base = mix3(base, glm::vec3(0.30f, 0.27f, 0.22f), dark * 0.5f);
                c.albedo[i] = base * (0.92f + 0.12f * grain);
                c.rough[i] = 0.93f;
            });
        }

        void bakeSnow(Canvas &c) {
            c.forEach([&](const int i, const float u, const float v) {
                const float f = fbm(u, v, 3, 6, 51u);
                const float sastrugi = fbm(u * 1.0f, v, 2, 2, 52u) * 0.5f + gnoise(u, v + 0.1f * f, 18, 53u) * 0.15f;
                c.height[i] = 0.5f + 0.25f * f + 0.15f * sastrugi;
                const float hollow = smooth(0.5f, 0.2f, c.height[i]);
                c.albedo[i] = mix3(glm::vec3(0.93f, 0.94f, 0.96f), glm::vec3(0.80f, 0.85f, 0.93f), hollow * 0.6f) *
                              (0.97f + 0.03f * gnoise(u, v, 200, 54u));
                c.rough[i] = 0.5f + 0.15f * (0.5f + 0.5f * f);
            });
        }

        /** Salt crust: plates of about half a metre with pressed-up rims. */
        void bakeSalt(Canvas &c) {
            c.forEach([&](const int i, const float u, const float v) {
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

        /** Cooled lava: ropes and blisters, full of small holes. */
        void bakeLavaRock(Canvas &c) {
            c.forEach([&](const int i, const float u, const float v) {
                const float bend = fbm(u, v, 3, 4, 101u);
                const float phase = (u + 0.22f * bend) * 14.0f + 2.0f * fbm(u, v, 5, 3, 102u);
                const float rope = 0.5f + 0.5f * std::sin(phase * 2.0f * PI);
                const Cell hole = worley(u, v, 46, 103u);
                const float pit = 1.0f - smooth(0.10f, 0.34f, hole.f1);
                const Cell block = worley(u + 0.06f * bend, v, 4, 104u);
                const float crack = 1.0f - smooth(0.0f, 0.05f, block.f2 - block.f1);
                c.height[i] = std::clamp(0.45f + 0.22f * rope * smooth(-0.3f, 0.3f, bend) + 0.18f * fbm(u, v, 7, 5, 105u) - 0.22f * pit - 0.3f * crack, 0.0f, 1.0f);
                c.albedo[i] = mix3(glm::vec3(0.070f, 0.066f, 0.066f), glm::vec3(0.155f, 0.135f, 0.125f), c.height[i]) * (1.0f - 0.45f * std::max(pit, crack));
                c.rough[i] = 0.8f;
            });
        }

        /** Cushions of moss: fine stems, higher in the middle of each cushion. */
        void bakeMoss(Canvas &c) {
            c.forEach([&](const int i, const float u, const float v) {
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

        /** Desert pavement: stones packed over sand. */
        void bakeGravel(Canvas &c) {
            c.forEach([&](const int i, const float u, const float v) {
                const float f = fbm(u, v, 8, 4, 121u);
                c.height[i] = 0.2f + 0.08f * f;
                c.albedo[i] = mix3(glm::vec3(0.34f, 0.28f, 0.21f), glm::vec3(0.44f, 0.37f, 0.28f), 0.5f + 0.5f * f);
                c.rough[i] = 0.92f;
            });
            stampPebbles(c, 2600, 0.006f, 0.016f, 122u, glm::vec3(0.20f, 0.17f, 0.15f), glm::vec3(0.44f, 0.38f, 0.31f), 0.26f);
            stampPebbles(c, 420, 0.016f, 0.036f, 123u, glm::vec3(0.17f, 0.15f, 0.14f), glm::vec3(0.42f, 0.36f, 0.30f), 0.32f);
        }

        /** Dried mud: plates with curled edges between deep cracks. */
        void bakeCracked(Canvas &c) {
            c.forEach([&](const int i, const float u, const float v) {
                const Cell plate = worley(u + 0.03f * fbm(u, v, 8, 3, 131u), v + 0.03f * fbm(u, v, 8, 3, 132u), 8, 133u);
                const float edge = plate.f2 - plate.f1;
                const float crack = 1.0f - smooth(0.03f, 0.10f, edge);
                const float curl = smooth(0.42f, 0.10f, edge);
                c.height[i] = 0.55f + 0.16f * curl + 0.05f * fbm(u, v, 14, 4, 134u) - 0.55f * crack;
                const float shade = static_cast<float>(plate.id & 0xFF) / 255.0f;
                c.albedo[i] = mix3(glm::vec3(0.36f, 0.27f, 0.19f), glm::vec3(0.46f, 0.36f, 0.26f), shade) * (0.94f + 0.08f * gnoise(u, v, 150, 135u)) * (1.0f - 0.7f * crack);
                c.rough[i] = 0.9f;
            });
        }

        void bakeLitter(Canvas &c) {
            c.forEach([&](const int i, const float u, const float v) {
                const float f = fbm(u, v, 6, 5, 61u);
                c.height[i] = 0.1f + 0.05f * f;
                c.albedo[i] = mix3(glm::vec3(0.07f, 0.05f, 0.035f), glm::vec3(0.12f, 0.09f, 0.06f), 0.5f + 0.5f * f);
                c.rough[i] = 0.9f;
            });
            Rng rng{62u};
            const glm::vec3 palette[] = {{0.36f, 0.20f, 0.08f}, {0.45f, 0.28f, 0.10f}, {0.26f, 0.15f, 0.07f},
                                         {0.52f, 0.36f, 0.14f}, {0.20f, 0.13f, 0.07f}, {0.40f, 0.33f, 0.16f}};
            constexpr int LEAVES = 1500;
            for (int k = 0; k < LEAVES; ++k) {
                const glm::vec2 a(rng.next(), rng.next());
                const float ang = rng.range(0, 2 * PI);
                const float len = rng.range(0.025f, 0.065f);
                const glm::vec3 col = palette[static_cast<int>(rng.next() * 5.999f)] * rng.range(0.75f, 1.15f);
                drawLeaf(c, a, glm::vec2(std::cos(ang), std::sin(ang)), len, LeafStyle{rng.range(0.3f, 0.48f), 1.0f, 6},
                         col, 0.2f + 0.7f * static_cast<float>(k) / LEAVES, rng.range(-0.08f, 0.12f), false);
            }
            // twigs and needles on top
            for (int k = 0; k < 220; ++k) {
                const glm::vec2 a(rng.next(), rng.next());
                const float ang = rng.range(0, 2 * PI);
                const bool needle = rng.next() < 0.7f;
                const float len = needle ? rng.range(0.015f, 0.03f) : rng.range(0.04f, 0.12f);
                drawLine(c, a, a + glm::vec2(std::cos(ang), std::sin(ang)) * len, needle ? 0.0012f : 0.003f,
                         needle ? glm::vec3(0.30f, 0.19f, 0.09f) : glm::vec3(0.18f, 0.13f, 0.09f), 0.95f, 0.85f);
            }
        }

        void bakeBark(Canvas &c) {
            c.forEach([&](const int i, const float u, const float v) {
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

        void bakeLeafCard(Canvas &c, const uint32_t kind) {
            for (int i = 0; i < c.size * c.size; ++i) {
                c.alpha[i] = 0;
                c.height[i] = 0;
                c.rough[i] = 0.6f;
            }
            Rng rng{80u + kind};
            const glm::vec3 base(0.16f, 0.28f, 0.08f);
            // twig: from the card's base (v = 0) toward its tip, gently curved
            const int twigPoints = 12;
            std::vector<glm::vec2> twig;
            for (int k = 0; k <= twigPoints; ++k) {
                const float t = static_cast<float>(k) / twigPoints;
                twig.emplace_back(0.5f + 0.05f * std::sin(t * 3.0f), 0.02f + t * (kind == 2 ? 0.9f : 0.72f));
            }
            for (int k = 0; k < twigPoints; ++k) {
                drawLine(c, twig[k], twig[k + 1], kind == 2 ? 0.006f : 0.008f * (1.0f - 0.5f * k / twigPoints),
                         glm::vec3(0.22f, 0.17f, 0.12f), 0.3f, 0.85f);
            }
            const auto twigAt = [&](const float t) {
                const float f = t * twigPoints;
                const int k = std::min(static_cast<int>(f), twigPoints - 1);
                return twig[k] + (twig[k + 1] - twig[k]) * (f - static_cast<float>(k));
            };
            if (kind == 0) { // broad leaves, alternate
                const int n = 11;
                for (int k = 0; k < n; ++k) {
                    const float t = 0.12f + 0.85f * static_cast<float>(k) / n;
                    const float side = k % 2 ? 1.0f : -1.0f;
                    const float ang = PI * 0.5f - side * rng.range(0.8f, 1.25f) * (1.0f - 0.35f * t);
                    const glm::vec2 dir(std::cos(ang), std::sin(ang));
                    const float len = rng.range(0.27f, 0.36f) * (1.0f - 0.3f * t);
                    const glm::vec3 col = base * rng.range(0.8f, 1.2f) * glm::vec3(rng.range(0.9f, 1.15f), 1, 1);
                    drawLeaf(c, twigAt(t), dir, len, LeafStyle{0.42f, 1.0f, 7}, col, 0.4f + 0.05f * k, 0.15f, true);
                }
                drawLeaf(c, twigAt(0.97f), glm::vec2(0, 1), 0.2f, LeafStyle{0.4f, 1.0f, 6}, base * 1.1f, 1.0f, 0.15f, true);
            } else if (kind == 1) { // small round leaves on short side shoots
                for (int k = 0; k < 9; ++k) {
                    const float t = 0.1f + 0.85f * static_cast<float>(k) / 9;
                    const float side = k % 2 ? 1.0f : -1.0f;
                    const float ang = PI * 0.5f - side * rng.range(0.6f, 1.1f);
                    const glm::vec2 a = twigAt(t);
                    const glm::vec2 b = a + glm::vec2(std::cos(ang), std::sin(ang)) * rng.range(0.15f, 0.28f);
                    drawLine(c, a, b, 0.003f, glm::vec3(0.24f, 0.19f, 0.13f), 0.35f, 0.85f);
                    for (int l = 0; l < 5; ++l) {
                        const float s = 0.2f + 0.8f * static_cast<float>(l) / 5;
                        const float la = ang + rng.range(-0.9f, 0.9f);
                        const glm::vec3 col = base * rng.range(0.85f, 1.3f) * glm::vec3(1.1f, 1.05f, 0.9f);
                        drawLeaf(c, a + (b - a) * s, glm::vec2(std::cos(la), std::sin(la)), rng.range(0.07f, 0.1f),
                                 LeafStyle{0.62f, 0.7f, 5}, col, 0.4f + 0.04f * static_cast<float>(k * 5 + l) / 5, 0.1f, true);
                    }
                }
            } else { // needles: dense spray along the twig
                for (int k = 0; k < 260; ++k) {
                    const float t = rng.range(0.03f, 0.98f);
                    const float side = rng.next() < 0.5f ? 1.0f : -1.0f;
                    const float ang = PI * 0.5f - side * rng.range(0.6f, 1.2f);
                    const glm::vec2 a = twigAt(t);
                    const float len = rng.range(0.12f, 0.2f) * (1.0f - 0.35f * t);
                    const glm::vec3 col = glm::vec3(0.10f, 0.22f, 0.10f) * rng.range(0.75f, 1.35f);
                    drawLine(c, a, a + glm::vec2(std::cos(ang), std::sin(ang)) * len, 0.0035f, col, 0.4f + rng.next() * 0.5f, 0.5f);
                }
            }
            // dilate leaf colour into transparent texels so mips do not darken the rims
            glm::vec3 mean(0);
            float count = 0;
            for (int i = 0; i < c.size * c.size; ++i) {
                if (c.alpha[i] > 0.5f) {
                    mean += c.albedo[i];
                    count += 1;
                }
            }
            mean /= std::max(count, 1.0f);
            for (int i = 0; i < c.size * c.size; ++i) {
                if (c.alpha[i] < 0.5f) c.albedo[i] = mean;
            }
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
            const int s = c.size;
            // cavity AO: height below its blurred neighbourhood
            std::vector<float> blur(s * s);
            const int r = std::max(2, s / 128);
            for (int y = 0; y < s; ++y) {
                for (int x = 0; x < s; ++x) {
                    float sum = 0;
                    int n = 0;
                    for (int dy = -r; dy <= r; dy += r) {
                        for (int dx = -r; dx <= r; dx += r) {
                            sum += c.height[c.index(x + dx, y + dy)];
                            ++n;
                        }
                    }
                    blur[y * s + x] = sum / static_cast<float>(n);
                }
            }
            for (int y = 0; y < s; ++y) {
                for (int x = 0; x < s; ++x) {
                    const int i = y * s + x;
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
    } // namespace

    MaterialBake bakeMaterials(const uint32_t size) {
        MaterialBake bake;
        bake.size = size;
        bake.layers = MaterialLayer::COUNT;
        const size_t layerBytes = static_cast<size_t>(size) * size * 4;
        bake.albedo.resize(layerBytes * bake.layers);
        bake.surface.resize(layerBytes * bake.layers);
        const auto bakeLayer = [&](const uint32_t layer) {
            const int s = static_cast<int>(size);
            const bool leaf = layer >= MaterialLayer::LEAF_BROAD && layer <= MaterialLayer::NEEDLES;
            Canvas c(s, !leaf);
            float strength = 6.0f;
            switch (layer) {
                case MaterialLayer::ROCK: bakeRock(c); strength = 10.0f; break;
                case MaterialLayer::SOIL: bakeSoil(c); strength = 9.0f; break;
                case MaterialLayer::GRASS_GROUND: bakeGrassGround(c); strength = 8.0f; break;
                case MaterialLayer::SAND: bakeSand(c); strength = 5.0f; break;
                case MaterialLayer::SNOW: bakeSnow(c); strength = 3.0f; break;
                case MaterialLayer::LITTER: bakeLitter(c); strength = 9.0f; break;
                case MaterialLayer::BARK: bakeBark(c); strength = 9.0f; break;
                case MaterialLayer::SALT: bakeSalt(c); strength = 6.0f; break;
                case MaterialLayer::LAVA_ROCK: bakeLavaRock(c); strength = 10.0f; break;
                case MaterialLayer::MOSS: bakeMoss(c); strength = 8.0f; break;
                case MaterialLayer::GRAVEL: bakeGravel(c); strength = 9.0f; break;
                case MaterialLayer::CRACKED: bakeCracked(c); strength = 9.0f; break;
                default: bakeLeafCard(c, layer - MaterialLayer::LEAF_BROAD); strength = 4.0f; break;
            }
            strength *= static_cast<float>(size) / 512.0f;
            encode(c, strength, bake.albedo.data() + layerBytes * layer, bake.surface.data() + layerBytes * layer, leaf);
        };
        const unsigned threads = std::max(1u, std::min(std::thread::hardware_concurrency(), 8u));
        std::vector<std::thread> pool;
        std::atomic<uint32_t> nextLayer{0};
        for (unsigned t = 0; t < threads; ++t) {
            pool.emplace_back([&] {
                for (uint32_t l = nextLayer++; l < bake.layers; l = nextLayer++) bakeLayer(l);
            });
        }
        for (auto &t: pool) t.join();
        return bake;
    }

} // namespace merutilm::biome
