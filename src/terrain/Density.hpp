//
// Created by Claude Opus 5.5 on 2026-12-22.
//
// CPU reference of shaders/include/density.glsl. Keep the two in lockstep (same operation order).

#pragma once
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <glm/glm.hpp>
#include "TerrainLayout.hpp"

namespace merutilm::biome::calc {

    inline uint32_t hash_lattice(const glm::ivec3 c, const uint32_t seed) {
        uint32_t h = static_cast<uint32_t>(c.x) * 0x8da6b343u ^ static_cast<uint32_t>(c.y) * 0xd8163841u ^
                     static_cast<uint32_t>(c.z) * 0xcb1ab31fu ^ seed * 0x165667b1u;
        h ^= h >> 16;
        h *= 0x7feb352du;
        h ^= h >> 15;
        h *= 0x846ca68bu;
        h ^= h >> 16;
        return h;
    }

    inline float grad_dot(const uint32_t h, const glm::vec3 f) {
        const uint32_t axis = h % 3u;
        glm::vec3 g = {((h >> 2) & 1u) == 1u ? 1.0f : -1.0f, ((h >> 3) & 1u) == 1u ? 1.0f : -1.0f,
                       ((h >> 4) & 1u) == 1u ? 1.0f : -1.0f};
        if (axis == 0u) g.x = 0.0f;
        else if (axis == 1u) g.y = 0.0f;
        else g.z = 0.0f;
        return g.x * f.x + g.y * f.y + g.z * f.z;
    }

    inline float gradient_noise(const glm::vec3 p, const uint32_t seed) {
        const glm::vec3 fl = glm::floor(p);
        const glm::ivec3 i = glm::ivec3(fl);
        const glm::vec3 f = p - fl;
        const glm::vec3 u = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);

        const float n000 = grad_dot(hash_lattice(i + glm::ivec3(0, 0, 0), seed), f - glm::vec3(0, 0, 0));
        const float n100 = grad_dot(hash_lattice(i + glm::ivec3(1, 0, 0), seed), f - glm::vec3(1, 0, 0));
        const float n010 = grad_dot(hash_lattice(i + glm::ivec3(0, 1, 0), seed), f - glm::vec3(0, 1, 0));
        const float n110 = grad_dot(hash_lattice(i + glm::ivec3(1, 1, 0), seed), f - glm::vec3(1, 1, 0));
        const float n001 = grad_dot(hash_lattice(i + glm::ivec3(0, 0, 1), seed), f - glm::vec3(0, 0, 1));
        const float n101 = grad_dot(hash_lattice(i + glm::ivec3(1, 0, 1), seed), f - glm::vec3(1, 0, 1));
        const float n011 = grad_dot(hash_lattice(i + glm::ivec3(0, 1, 1), seed), f - glm::vec3(0, 1, 1));
        const float n111 = grad_dot(hash_lattice(i + glm::ivec3(1, 1, 1), seed), f - glm::vec3(1, 1, 1));

        const float x00 = glm::mix(n000, n100, u.x);
        const float x10 = glm::mix(n010, n110, u.x);
        const float x01 = glm::mix(n001, n101, u.x);
        const float x11 = glm::mix(n011, n111, u.x);
        const float y0 = glm::mix(x00, x10, u.y);
        const float y1 = glm::mix(x01, x11, u.y);
        return glm::mix(y0, y1, u.z);
    }

    inline float fbm(glm::vec3 p, const int octaves, const uint32_t seed) {
        float sum = 0.0f;
        float amp = 1.0f;
        float norm = 0.0f;
        for (int o = 0; o < octaves; ++o) {
            sum += amp * gradient_noise(p, seed + static_cast<uint32_t>(o) * 101u);
            norm += amp;
            amp *= 0.5f;
            p *= 2.0f;
        }
        return sum / norm;
    }

    struct Doline {
        glm::vec2 centre;
        float radius;
        float depth;
        float pitDepth;
    };

    inline bool doline_at(const glm::vec2 xz, const uint32_t seed, Doline &dl) {
        constexpr float CELL = 300.0f;
        const glm::ivec2 cell = glm::ivec2(glm::floor(xz / CELL));
        const uint32_t h = hash_lattice({cell.x, 7, cell.y}, seed + 50u);
        dl.centre = (glm::vec2(cell) + 0.25f +
                     0.5f * glm::vec2(static_cast<float>((h >> 8) & 255u), static_cast<float>((h >> 16) & 255u)) /
                             255.0f) * CELL;
        dl.radius = 25.0f + 40.0f * static_cast<float>((h >> 24) & 15u) / 15.0f;
        dl.depth = 8.0f + 22.0f * static_cast<float>((h >> 4) & 15u) / 15.0f;
        dl.pitDepth = (h >> 28) < 6u ? 60.0f + 440.0f * static_cast<float>((h >> 20) & 15u) / 15.0f : 0.0f;
        return (h & 255u) < 80u;
    }

    inline glm::vec2 doline_offset(const glm::vec2 xz, const glm::vec2 centre, const uint32_t seed) {
        return xz - centre + glm::vec2(gradient_noise(glm::vec3(xz / 35.0f, 9.5f), seed + 51u),
                                       gradient_noise(glm::vec3(xz / 35.0f, 10.5f), seed + 51u)) * 8.0f;
    }

    inline float karst_mask(const glm::vec2 xz, const float landHeight, const uint32_t seed) {
        return glm::smoothstep(4.0f, 12.0f, landHeight) *
               glm::smoothstep(-0.1f, 0.2f, gradient_noise(glm::vec3(xz / 2500.0f, 11.5f), seed + 52u));
    }

    /** Sea-level temperature: -14 .. 34 deg C, 7 km features (climate). */
    inline float climate_temperature_sea(const glm::vec2 xz, const uint32_t seed) {
        return 10.0f + 24.0f * std::clamp(fbm(glm::vec3(xz / 7000.0f, 11.5f), 3, seed + 70u) * 1.7f, -1.0f, 1.0f);
    }

    inline float climate_humidity(const glm::vec2 xz, const uint32_t seed) {
        return std::clamp(0.5f + 0.6f * fbm(glm::vec3(xz / 5200.0f, 12.5f), 3, seed + 71u) * 1.6f, 0.0f, 1.0f);
    }

    /** Swamps: very humid, not cold, low and near the base level. Shared by the terrain (flat hummocky relief with
     *  standing water at base + SWAMP_WATER_OFFSET) and the biome classification. */
    inline float swamp_weight(const glm::vec2 xz, const float base, const uint32_t seed) {
        if (base > 20.0f || base < -1.0f) return 0.0f;
        const float t = climate_temperature_sea(xz, seed) - 0.0065f * std::max(base, 0.0f);
        return glm::smoothstep(0.80f, 0.88f, climate_humidity(xz, seed)) * glm::smoothstep(7.0f, 11.0f, t) *
               (1.0f - glm::smoothstep(14.0f, 20.0f, base)) * glm::smoothstep(-0.5f, 1.0f, base);
    }
    inline constexpr float SWAMP_WATER_OFFSET = 0.15f;

    /** Ridged multifractal (Musgrave): sharp crests, each octave weighted by the previous one. ~0 .. 1. */
    inline float ridged_noise(const glm::vec2 p, const int octaves, const uint32_t seed) {
        float sum = 0, amplitude = 0.5f, frequency = 1, weight = 1;
        for (int i = 0; i < octaves; ++i) {
            float n = 1.0f - std::abs(gradient_noise(glm::vec3(p * frequency, 13.5f + static_cast<float>(i)), seed + static_cast<uint32_t>(i)) * 1.4f);
            n = std::max(n, 0.0f);
            n *= n * weight;
            weight = std::clamp(n * 1.8f, 0.0f, 1.0f);
            sum += n * amplitude;
            frequency *= 2.03f;
            amplitude *= 0.5f;
        }
        return sum;
    }

    /**
     * Gully noise (erosion look, after Johansen's slope-aligned "erosion filter"): stripes running along `dir`
     * (downslope), one randomly offset stripe set per jittered cell, blended with Gaussian weights. ~[-1, 1].
     */
    inline float gully_noise(const glm::vec2 p, const glm::vec2 dir, const float wavelength, const uint32_t seed) {
        const glm::vec2 q = p / wavelength;
        const glm::vec2 fl = glm::floor(q);
        const glm::ivec2 c(fl);
        const glm::vec2 f = q - fl;
        const glm::vec2 perp(-dir.y, dir.x);
        float sum = 0.0f, wsum = 0.0f;
        for (int j = -1; j <= 1; ++j) {
            for (int i = -1; i <= 1; ++i) {
                const uint32_t h = hash_lattice(glm::ivec3(c.x + i, 9, c.y + j), seed);
                const glm::vec2 point = glm::vec2(static_cast<float>(i), static_cast<float>(j)) +
                                        glm::vec2(static_cast<float>(h & 0xFFFFu), static_cast<float>(h >> 16)) / 65536.0f;
                const glm::vec2 d = f - point;
                const float w = std::exp(-glm::dot(d, d) * 2.0f);
                sum += std::cos(glm::dot(d, perp) * 6.2831853f * 2.0f) * w;
                wsum += w;
            }
        }
        return sum / std::max(wsum, 1e-6f);
    }

    /**
     * Mountain ranges (30 km scale mask) with ridged crests (12 km): peaks ~4.5 km, the cores of the highest ranges
     * ~8.5 km (extreme altitude). Returns the added height; rugged (0 .. 1) is the share of steep rocky relief.
     */
    inline float mountain_range(const glm::vec2 xz, const float inland, const uint32_t seed, float *rugged) {
        const float r = fbm(glm::vec3(xz / 30000.0f, 14.5f), 3, seed + 80u) * 1.6f;
        const float range = glm::smoothstep(0.05f, 0.45f, r) * inland;
        if (range <= 0.0f) {
            *rugged = 0.0f;
            return 0.0f;
        }
        const float crest = std::clamp((ridged_noise(xz / 12000.0f, 5, seed + 81u) - 0.2f) / 0.6f, 0.0f, 1.0f);
        const float core = glm::smoothstep(0.55f, 0.85f, r);
        *rugged = range * crest;
        const float scale = range * (4500.0f + 4000.0f * core);
        float height = std::pow(crest, 1.5f) * scale;
        // erosion: gullies down the flanks (slope from the coarse crest field), none on the crests and valley floors
        if (height > 30.0f) {
            constexpr float E = 120.0f;
            const float c0 = ridged_noise(xz / 12000.0f, 2, seed + 81u);
            const float cx = ridged_noise((xz + glm::vec2(E, 0.0f)) / 12000.0f, 2, seed + 81u);
            const float cz = ridged_noise((xz + glm::vec2(0.0f, E)) / 12000.0f, 2, seed + 81u);
            const glm::vec2 g = glm::vec2(cx - c0, cz - c0) / E * scale * 1.6f;
            const float slope = glm::length(g);
            const glm::vec2 along = g / std::max(slope, 1e-6f);
            const float gully = 0.65f * gully_noise(xz, along, 700.0f, seed + 82u) +
                                0.35f * gully_noise(xz, along, 260.0f, seed + 83u);
            const float flank = glm::smoothstep(0.15f, 0.7f, slope) * glm::smoothstep(0.05f, 0.3f, crest) *
                                (1.0f - glm::smoothstep(0.85f, 1.0f, crest));
            height += (gully - 0.35f) * flank * (60.0f + 0.04f * height);
        }
        return std::max(height, 0.0f);
    }

    /** Low-frequency continental level (no hills or mountains): the plain the rivers run on. */
    inline float continent_level(const glm::vec2 xz, const uint32_t seed) {
        const float c = fbm(glm::vec3(xz / 900.0f, 0.5f), 4, seed + 1u) * 1.6f;
        return glm::mix(-35.0f, 6.0f, glm::smoothstep(-0.35f, -0.05f, c)) + glm::smoothstep(-0.05f, 0.6f, c) * 28.0f;
    }

    /** Land surface before rivers and lakes; level: the low-frequency continental part (no hills or mountains). */
    inline float raw_land(const glm::vec2 xz, const uint32_t seed, float *mountain, float *level) {
        const float c = fbm(glm::vec3(xz / 900.0f, 0.5f), 4, seed + 1u) * 1.6f;
        const float e = fbm(glm::vec3(xz / 600.0f, 1.5f), 3, seed + 2u) * 1.6f;
        const float w = fbm(glm::vec3(xz / 300.0f, 2.5f), 3, seed + 3u) * 1.6f;
        const float ridged = 1.0f - std::abs(w);
        const float h = glm::mix(-35.0f, 6.0f, glm::smoothstep(-0.35f, -0.05f, c)) +
                        glm::smoothstep(-0.05f, 0.6f, c) * 28.0f;
        *level = h;
        *mountain = glm::smoothstep(-0.1f, 0.45f, c) * (1.0f - glm::smoothstep(-0.3f, 0.5f, e)) * ridged * ridged;
        float rugged;
        // inland: away from the 50 km ocean basins (a large-scale mask: the 900 m coast noise would cut the ranges)
        const float ocean = fbm(glm::vec3(xz / 50000.0f, 6.5f), 3, seed + 40u) * 1.6f;
        float land = h + *mountain * 95.0f + mountain_range(xz, glm::smoothstep(-0.05f, 0.3f, ocean), seed, &rugged);
        *mountain = std::max(*mountain, rugged);
        Doline dl;
        if (doline_at(xz, seed, dl)) {
            const glm::vec2 o = doline_offset(xz, dl.centre, seed);
            const float r2 = glm::dot(o, o) / (dl.radius * dl.radius);
            if (r2 < 1.0f) {
                land -= dl.depth * (1.0f - r2) * (1.0f - r2) * karst_mask(xz, land, seed);
            }
        }
        return land;
    }

    // ---------------- rivers and lakes (shaders/include/density.glsl: carveWater) ----------------
    inline constexpr float RIVER_MAX_RELIEF = 160.0f;
    inline constexpr float LAKE_CELL = 1800.0f;

    struct InlandWater {
        enum Kind : uint32_t { NONE = 0, RIVER = 2, LAKE = 3 };
        float level = -1e9f;  // water surface height
        float weight = 0.0f;  // > 0: water surface drawn here (hidden where the carved ground is above the level)
        Kind kind = NONE;
    };

    inline float river_distance(const glm::vec2 xz, const uint32_t seed) {
        const glm::vec2 warp = {gradient_noise(glm::vec3(xz / 1700.0f, 22.5f), seed + 91u),
                                gradient_noise(glm::vec3(xz / 1700.0f, 23.5f), seed + 92u)};
        const float n = gradient_noise(glm::vec3((xz + warp * 900.0f) / 3600.0f, 21.5f), seed + 90u);
        return std::abs(n) * 2200.0f;
    }

    /** Rivers from the foothills to the coast and dammed basin lakes carved into the land; see density.glsl. */
    inline float carve_water(const glm::vec2 xz, const float land, const float level, const uint32_t seed,
                             InlandWater &water) {
        water = {};
        float h = land;
        const float hum = climate_humidity(xz, seed);
        const float Wp = std::max(0.15f, level * 0.85f - 0.7f);
        const float relief = land - Wp;
        const float halfW = glm::mix(4.0f, 22.0f, 1.0f - glm::smoothstep(4.0f, 60.0f, Wp)) *
                            glm::smoothstep(0.12f, 0.32f, hum) *
                            (1.0f - glm::smoothstep(RIVER_MAX_RELIEF * 0.55f, RIVER_MAX_RELIEF, relief)) *
                            glm::smoothstep(-4.0f, 1.0f, land);
        if (halfW > 1.5f) {
            const float t = river_distance(xz, seed);
            const float valley = halfW * 1.6f + 2.5f * std::max(relief, 0.0f) + 6.0f;
            if (t < valley) {
                constexpr float E = 4.0f;
                const glm::vec2 g = glm::vec2(river_distance(xz + glm::vec2(E, 0.0f), seed) - river_distance(xz - glm::vec2(E, 0.0f), seed),
                                              river_distance(xz + glm::vec2(0.0f, E), seed) - river_distance(xz - glm::vec2(0.0f, E), seed)) /
                                    (2.0f * E);
                const glm::vec2 centre = xz - g / std::max(glm::dot(g, g), 1e-4f) * t;
                const float W = std::max(0.15f, continent_level(centre, seed) * 0.85f - 0.7f);
                const float depth = 0.8f + halfW * 0.08f;
                if (t < halfW) {
                    h = std::min(h, W + 0.4f - (depth + 0.4f) * (1.0f - (t / halfW) * (t / halfW)));
                } else {
                    h = W + 0.4f + (land - W - 0.4f) * glm::smoothstep(halfW, valley, t);
                }
                water.level = W;
                water.weight = (1.0f - glm::smoothstep(halfW, valley, t)) * glm::smoothstep(0.0f, 1.5f, land);
                water.kind = InlandWater::RIVER;
            }
        }
        const glm::ivec2 cell = glm::ivec2(glm::floor(xz / LAKE_CELL));
        const uint32_t hc = hash_lattice({cell.x, 9, cell.y}, seed + 95u);
        if ((hc & 255u) < 128u) {
            const glm::vec2 centre =
                    (glm::vec2(cell) + 0.32f +
                     0.36f * glm::vec2(static_cast<float>((hc >> 8) & 255u), static_cast<float>((hc >> 16) & 255u)) / 255.0f) *
                    LAKE_CELL;
            const float radius = 120.0f + 240.0f * static_cast<float>((hc >> 24) & 15u) / 15.0f;
            float r = glm::length(xz - centre) / radius;
            if (r < 1.7f) {
                const float shore = 1.0f + 0.22f * gradient_noise(glm::vec3(xz / 160.0f, 25.5f), seed + 96u) +
                                    0.1f * gradient_noise(glm::vec3(xz / 45.0f, 26.5f), seed + 97u);
                r /= shore;
                float cm, cl, rm;
                const float centreLand = raw_land(centre, seed, &cm, &cl);
                const float rim = std::min(std::min(raw_land(centre + glm::vec2(radius * 1.2f, 0.0f), seed, &rm, &cl),
                                                    raw_land(centre - glm::vec2(radius * 1.2f, 0.0f), seed, &rm, &cl)),
                                           std::min(raw_land(centre + glm::vec2(0.0f, radius * 1.2f), seed, &rm, &cl),
                                                    raw_land(centre - glm::vec2(0.0f, radius * 1.2f), seed, &rm, &cl)));
                const float L = std::min(centreLand - 1.5f, rim - 1.0f);
                if (L > 2.0f && L < 2600.0f && cm < 0.55f && centreLand - L < 25.0f && r < 1.6f) {
                    const float depth = 2.0f + radius * 0.035f;
                    if (r < 1.0f) {
                        h = std::min(h, L - depth * (1.0f - r * r) + 0.3f * glm::smoothstep(0.8f, 1.0f, r));
                    }
                    if (r >= 1.0f) { // shore ring: graded beach + dam (density.glsl)
                        const float beach = L + 0.3f + (r - 1.0f) * radius * 0.05f;
                        const float upper = glm::mix(L + 0.3f, h, glm::smoothstep(1.0f, 1.45f, r));
                        const float lower = std::min(beach, h + 3.0f) - glm::smoothstep(1.3f, 1.6f, r) * 1000.0f;
                        h = std::max(std::min(h, upper), lower);
                    }
                    water.level = L;
                    water.weight = 1.0f - glm::smoothstep(1.0f, 1.3f, r);
                    water.kind = InlandWater::LAKE;
                }
            }
        }
        return h;
    }

    inline float base_height_water(const glm::vec2 xz, const uint32_t seed, float *mountain, InlandWater &water) {
        float level;
        float land = raw_land(xz, seed, mountain, &level);
        land = carve_water(xz, land, level, seed, water);

        const float o = fbm(glm::vec3(xz / 50000.0f, 6.5f), 3, seed + 40u) * 1.6f;
        const float basin = glm::smoothstep(-0.1f, 0.35f, -o);
        const float abyss = 4500.0f + 1500.0f * fbm(glm::vec3(xz / 7000.0f, 7.5f), 2, seed + 41u);
        float trench = glm::smoothstep(0.75f, 1.0f,
                                       1.0f - std::abs(gradient_noise(glm::vec3(xz / 30000.0f, 8.5f), seed + 42u)));
        trench *= trench;
        const float seabed = -abyss - (Constants::MAX_OCEAN_DEPTH - abyss) * trench * glm::smoothstep(0.6f, 1.0f, basin);
        *mountain *= 1.0f - basin;
        if (basin > 0.0f) water.weight *= 1.0f - glm::smoothstep(0.0f, 0.05f, basin);
        return glm::mix(land, seabed, basin);
    }

    inline float base_height(const glm::vec2 xz, const uint32_t seed, float *mountain) {
        InlandWater water;
        return base_height_water(xz, seed, mountain, water);
    }

    /** Inland water (river / lake) at xz; kind NONE when there is none. */
    inline InlandWater inland_water(const glm::vec2 xz, const uint32_t seed) {
        float mountain;
        InlandWater water;
        base_height_water(xz, seed, &mountain, water);
        return water;
    }

    inline float cave_weight_for_voxel(const float voxel) { return 1.0f - glm::smoothstep(2.0f, 4.0f, voxel); }

    inline float mantle_ceiling(const glm::vec2 xz, const uint32_t seed) {
        const float broad = fbm(glm::vec3(xz / 1800.0f, 3.5f), 3, seed + 30u) * 110.0f;
        float ridge = 1.0f - std::abs(gradient_noise(glm::vec3(xz / 140.0f, 4.5f), seed + 31u));
        ridge *= ridge;
        ridge *= ridge * ridge;
        return Constants::MANTLE_CEILING + broad - ridge * 170.0f;
    }

    inline float pit_density(const glm::vec3 p, const float h, const uint32_t seed) {
        Doline dl;
        if (!doline_at({p.x, p.z}, seed, dl) || dl.pitDepth <= 0.0f) {
            return 1000.0f;
        }
        const glm::vec2 xz = {p.x, p.z};
        const float mask = karst_mask(xz, h + dl.depth, seed);
        const float z = h - p.y;
        const glm::vec2 q = doline_offset(xz, dl.centre, seed) +
                            glm::vec2(gradient_noise(p / 10.0f, seed + 54u),
                                      gradient_noise(p / 10.0f + glm::vec3(5.2f, 1.3f, 7.7f), seed + 54u)) * 4.0f;
        const float ledges = glm::smoothstep(0.6f, 1.0f, glm::fract(z / 22.0f)) * 0.25f;
        float radius = dl.radius * 0.35f *
                       (0.8f + ledges + 0.15f * gradient_noise(glm::vec3(xz / 9.0f, p.y / 14.0f), seed + 53u));
        radius *= mask * (1.0f - glm::smoothstep(dl.pitDepth * 0.7f, dl.pitDepth, z));
        return (glm::length(q) - radius) * 0.45f;
    }

    inline float fissure_density(const glm::vec3 p, const uint32_t seed) {
        const float zone = glm::smoothstep(0.1f, 0.35f, gradient_noise(p / 1500.0f, seed + 60u));
        if (zone <= 0.0f) {
            return 1000.0f;
        }
        const glm::vec2 tilt = glm::vec2(gradient_noise(glm::vec3(glm::vec2(p.x, p.z) / 4000.0f, 12.5f), seed + 61u),
                                         gradient_noise(glm::vec3(glm::vec2(p.x, p.z) / 4000.0f, 13.5f), seed + 61u)) *
                               0.9f;
        const glm::vec3 q = {p.x + p.y * tilt.x, p.y, p.z + p.y * tilt.y};
        const float n = gradient_noise({q.x / 260.0f, q.y / 1100.0f, q.z / 260.0f}, seed + 62u);
        const float width = (0.006f + 0.010f * (gradient_noise(p / 90.0f, seed + 63u) * 0.5f + 0.5f)) * zone;
        const float open = glm::smoothstep(-0.2f, 0.15f, gradient_noise({q.x / 150.0f, q.y / 220.0f, q.z / 150.0f},
                                                                         seed + 64u));
        return (std::abs(n) - width * open) * 260.0f * 0.45f;
    }

    inline float lava_tube_density(const glm::vec3 p, const uint32_t seed) {
        const float g = glm::smoothstep(7500.0f, 9000.0f, -p.y) *
                        glm::smoothstep(0.2f, 0.35f, gradient_noise(p / 900.0f, seed + 72u));
        if (g <= 0.0f) {
            return 1000.0f;
        }
        const glm::vec3 q = {p.x / 220.0f, p.y / 70.0f, p.z / 220.0f};
        const float n1 = gradient_noise(q, seed + 70u);
        const float n2 = gradient_noise(q + glm::vec3(31.7f, -5.3f, 11.1f), seed + 71u);
        return (std::abs(n1) + std::abs(n2) - 0.045f * g) * 70.0f * 0.45f;
    }

    inline float terrain_density(const glm::vec3 p, const uint32_t seed, const float caveWeight = 1.0f) {
        float mountain;
        InlandWater water;
        const float h = base_height_water(glm::vec2(p.x, p.z), seed, &mountain, water);
        const float swamp = swamp_weight(glm::vec2(p.x, p.z), h, seed);
        float d = (h - p.y) * 0.12f + fbm(p / 35.0f, 3, seed + 4u) * (1.2f + mountain * 2.5f) * glm::mix(1.0f, 0.14f, swamp) *
                                              glm::mix(1.0f, 0.3f, water.weight);
        if (swamp > 0.0f) d += swamp * gradient_noise(p / 6.0f, seed + 5u) * 0.07f; // hummocks ~0.6 m
        const float depth = h - p.y;
        d = std::min(d, std::max(p.y - std::min(mantle_ceiling(glm::vec2(p.x, p.z), seed), h - 250.0f),
                                 Constants::MANTLE_FLOOR - p.y) * 0.12f);

        const float cheese =
                (0.36f + 0.12f * glm::smoothstep(500.0f, 9000.0f, depth) - gradient_noise(p / 38.0f, seed + 10u)) * 5.0f;
        const float s1 = gradient_noise(p / 26.0f, seed + 11u);
        const float s2 = gradient_noise(p / 26.0f + glm::vec3(17.3f, 5.1f, -9.7f), seed + 12u);
        const float spaghetti = (std::abs(s1) + std::abs(s2) - 0.075f) * 12.0f;
        const float region = glm::smoothstep(-0.1f, 0.2f, gradient_noise(p / 420.0f, seed + 13u));
        float cave = std::min(std::min(cheese, spaghetti) + (1.0f - region) * 6.0f,
                              std::min(fissure_density(p, seed), lava_tube_density(p, seed)));
        cave += (1.0f - glm::smoothstep(-2.0f, 6.0f, h)) * 8.0f * (1.0f - glm::smoothstep(60.0f, 120.0f, depth));
        cave += std::max(0.0f, 9.0f - depth) * 0.45f;
        cave += std::max(0.0f, Constants::MANTLE_LAVA_LEVEL - p.y) * 0.5f;
        cave = std::min(cave, pit_density(p, h, seed));
        const float weight = caveWeight;
        if (weight <= 0.0f) {
            return d;
        }
        return std::min(d, glm::mix(d + 1.0f, cave, weight));
    }

    /**
     * Mirrors caveWeightAt in chunk_density.comp: points on or inside the next finer level's region (hole, given by
     * its world min and that level's voxel, 0 = none) use the finer level's weight.
     */
    inline float cave_weight_at(const glm::vec3 p, const float voxel, const glm::vec4 hole) {
        float weight = cave_weight_for_voxel(voxel);
        if (hole.w > 0.0f) {
            const glm::vec3 lo = glm::vec3(hole);
            const glm::vec3 hi = lo + static_cast<float>(merutilm::biome::Constants::HOLE_CHUNKS * merutilm::biome::Constants::CHUNK_CELLS) * voxel;
            if (glm::all(glm::greaterThanEqual(p, lo)) && glm::all(glm::lessThanEqual(p, hi))) {
                weight = std::max(weight, cave_weight_for_voxel(hole.w));
            }
        }
        return weight;
    }

    /** Value written by chunk_density.comp at padded sample s (cell coordinate s - 1). */
    inline float chunk_sample(const glm::ivec3 s, const glm::vec3 origin, const float voxel, const uint32_t seed,
                              const glm::vec4 hole = glm::vec4(0.0f)) {
        const glm::vec3 p = origin + (glm::vec3(s) - 1.0f) * voxel;
        return terrain_density(p, seed, cave_weight_at(p, voxel, hole));
    }

    /**
     * Highest solid point below the sky at (x, z): the surface a walker stands on (cave ceilings excluded because the
     * search starts above the surface and stops at the first solid sample).
     */
    inline float surface_height(const float x, const float z, const uint32_t seed) {
        float mountain;
        const float h = base_height({x, z}, seed, &mountain);
        float hi = h + 34.0f; // above any possible surface (noise margin 31 m)
        float step = 1.0f;
        float y = hi;
        while (y > h - 80.0f && terrain_density({x, y, z}, seed) <= 0.0f) {
            y -= step;
        }
        // refine between y (solid) and y + step (air)
        float lo = y;
        hi = y + step;
        for (int i = 0; i < 12; ++i) {
            const float mid = 0.5f * (lo + hi);
            if (terrain_density({x, mid, z}, seed) > 0.0f) lo = mid;
            else hi = mid;
        }
        return 0.5f * (lo + hi);
    }

    /** Highest solid point at most maxDrop below y (cave floors when walking underground); NaN if none. */
    inline float floor_below(const float x, const float y, const float z, const uint32_t seed, const float maxDrop) {
        constexpr float STEP = 0.5f;
        float probe = y;
        while (probe > y - maxDrop && terrain_density({x, probe, z}, seed) <= 0.0f) {
            probe -= STEP;
        }
        if (probe <= y - maxDrop) {
            return std::nanf("");
        }
        float lo = probe, hi = probe + STEP;
        for (int i = 0; i < 10; ++i) {
            const float mid = 0.5f * (lo + hi);
            if (terrain_density({x, mid, z}, seed) > 0.0f) lo = mid;
            else hi = mid;
        }
        return 0.5f * (lo + hi);
    }
} // namespace merutilm::biome::calc
