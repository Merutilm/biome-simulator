//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// CPU reference of shaders/include/density.glsl. Keep the two in lockstep (same operation order).

#pragma once
#include "Drainage.hpp"
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <array>
#include <optional>
#include <glm/glm.hpp>
#include "BiomeTable.hpp"
#include "TerrainLayout.hpp"

namespace merutilm::biome::calc {

    inline uint32_t finish_hash(uint32_t h) {
        h ^= h >> 16;
        h *= 0x7feb352du;
        h ^= h >> 15;
        h *= 0x846ca68bu;
        h ^= h >> 16;
        return h;
    }

    inline uint32_t hash_lattice(const glm::ivec3 c, const uint32_t seed) {
        return finish_hash(static_cast<uint32_t>(c.x) * 0x8da6b343u ^ static_cast<uint32_t>(c.y) * 0xd8163841u ^
                           static_cast<uint32_t>(c.z) * 0xcb1ab31fu ^ seed * 0x165667b1u);
    }

    /** The edge direction of a hash: grad_dot(h, f) == dot(grad_direction(h), f). */
    inline glm::vec3 grad_direction(const uint32_t h) {
        glm::vec3 g = {((h >> 2) & 1u) == 1u ? 1.0f : -1.0f, ((h >> 3) & 1u) == 1u ? 1.0f : -1.0f,
                       ((h >> 4) & 1u) == 1u ? 1.0f : -1.0f};
        g[static_cast<int32_t>(h % 3u)] = 0.0f;
        return g;
    }

    inline float grad_dot(const uint32_t h, const glm::vec3 f) { return glm::dot(grad_direction(h), f); }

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

    /** gradient_noise and its exact derivative: xyz = gradient per lattice cell, w = value. */
    inline glm::vec4 gradient_noise_slope(const glm::vec3 p, const uint32_t seed) {
        const glm::vec3 fl = glm::floor(p);
        const glm::ivec3 cell = glm::ivec3(fl);
        const glm::vec3 f = p - fl;
        const glm::vec3 u = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
        const glm::vec3 du = 30.0f * f * f * (f * (f - 2.0f) + 1.0f);
        const glm::vec4 weights = {(1.0f - u.y) * (1.0f - u.z), u.y * (1.0f - u.z), (1.0f - u.y) * u.z, u.y * u.z};

        // values at the corners (y, z) = 00, 10, 01, 11: at x = 0 and x = 1
        glm::vec4 low, high;
        glm::vec3 slope(0.0f);
        for (int32_t i = 0; i < 4; ++i) {
            const glm::ivec3 corner = {0, i & 1, i >> 1};
            const glm::vec3 d0 = grad_direction(hash_lattice(cell + corner, seed));
            const glm::vec3 d1 = grad_direction(hash_lattice(cell + corner + glm::ivec3(1, 0, 0), seed));
            const glm::vec3 from = f - glm::vec3(corner);
            low[i] = glm::dot(d0, from);
            high[i] = glm::dot(d1, from) - d1.x;
            slope += weights[i] * glm::mix(d0, d1, u.x);
        }
        const glm::vec4 across = glm::mix(low, high, u.x);
        slope += du * glm::vec3(glm::dot(high - low, weights), glm::mix(across.y - across.x, across.w - across.z, u.z),
                                glm::mix(across.z - across.x, across.w - across.y, u.y));
        return {slope, glm::dot(across, weights)};
    }

    inline float fbm(glm::vec3 p, const uint32_t octaves, const uint32_t seed) {
        float sum = 0.0f;
        float amp = 1.0f;
        float norm = 0.0f;
        for (uint32_t o = 0; o < octaves; ++o) {
            sum += amp * gradient_noise(p, seed + static_cast<uint32_t>(o) * 101u);
            norm += amp;
            amp *= 0.5f;
            p *= 2.0f;
        }
        return sum / norm;
    }

    // one doline at most per square of this size (m)
    inline constexpr float KARST_CELL = 300.0f;

    struct Doline {
        glm::vec2 centre;
        float radius;
        float depth;
        float pitDepth;
    };

    inline bool doline_at(const glm::vec2 xz, const uint32_t seed, Doline &dl) {
        const glm::ivec2 cell = glm::ivec2(glm::floor(xz / KARST_CELL));
        const uint32_t h = hash_lattice({cell.x, 7, cell.y}, seed + 50u);
        dl.centre = (glm::vec2(cell) + 0.25f +
                     0.5f * glm::vec2(static_cast<float>((h >> 8) & 255u), static_cast<float>((h >> 16) & 255u)) /
                             255.0f) * KARST_CELL;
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

    // m, features of the temperature and the humidity
    inline constexpr float CLIMATE_SCALE = 120000.0f;

    // m, distance of the centres of the biome zones; two zones blend over the second distance at their border
    inline constexpr float ZONE_CELL = 29000.0f;
    inline constexpr float ZONE_BORDER = 1000.0f;

    /** Continental scale at one point: oceans and plateaus about 1000 km wide. */
    struct Continent {
        float ocean = 0;    // -1 .. 1: < -0.1 ocean basins, > 0.3 far inland
        float deep = 0;     // 0 .. 1: the continental slope down to the sea floor, without the gulfs of ocean
        float plateau = 0;  // the land is raised by this (m)
        float flatness = 1; // 1: the plateau height is the same all around, 0: on its slope
    };

    /**
     * How far inside of a continent, about -1 .. 1. The world starts at the origin: within ~85 km always the value of a
     * coastal lowland, whatever the seed (and no noise to compute), blending into the noise over the next 200 km.
     */
    inline float continent_core(const glm::vec2 xz, const uint32_t seed) {
        constexpr float HOME_RADIUS = 200000.0f, HOME_CORE = 0.06f;
        const float home = std::min(1.2f * std::exp(-glm::dot(xz, xz) / (HOME_RADIUS * HOME_RADIUS)), 1.0f);
        if (home >= 1.0f) return HOME_CORE;
        return glm::mix(fbm(glm::vec3(xz / 1300000.0f, 15.5f), 3, seed + 43u) * 1.6f, HOME_CORE, home);
    }

    /** 50 km noise: gulfs, islands and inland seas along the coasts of the continents. */
    inline float ocean_noise(const glm::vec2 xz, const uint32_t seed) {
        return fbm(glm::vec3(xz / 50000.0f, 6.5f), 3, seed + 40u) * 1.6f;
    }

    /** Height of the plateau at xz (only inside the continents); flatness as in Continent. */
    inline float plateau_height(const glm::vec2 xz, const float core, const float ocean, const uint32_t seed, float *flatness) {
        constexpr float HEIGHT = 5000.0f, MARGIN = 0.05f;
        *flatness = 1.0f;
        const float inner = (core - 0.08f) / 0.17f;
        if (inner <= -MARGIN) return 0.0f;
        const float high = (fbm(glm::vec3(xz / 1100000.0f, 16.5f), 4, seed + 44u) * 1.6f + 0.05f * ocean - 0.02f) / 0.14f;
        const float lowest = std::min(high, inner);
        *flatness = glm::smoothstep(0.0f, MARGIN, std::max(-lowest, lowest - 1.0f));
        return HEIGHT * glm::smoothstep(0.0f, 1.0f, high) * glm::smoothstep(0.0f, 1.0f, inner);
    }

    /** Rises and falls of the plateaus: 1000 m, about 60 km apart, slopes of about 2 degrees. plateau: height of the plateau. */
    inline float plateau_swell(const glm::vec2 xz, const float plateau, const uint32_t seed) {
        if (plateau <= 0.0f) return 0.0f;
        const float n = fbm(glm::vec3(xz / 32000.0f, 17.5f), 2, seed + 47u);
        return 1000.0f * glm::smoothstep(1500.0f, 5000.0f, plateau) * glm::smoothstep(-0.45f, 0.45f, n);
    }

    inline Continent continent(const glm::vec2 xz, const uint32_t seed) {
        const float core = continent_core(xz, seed);
        const float ocean = ocean_noise(xz, seed);
        Continent result;
        result.ocean = std::clamp(0.45f * ocean + 2.2f * core + 0.12f, -1.0f, 1.0f);
        result.deep = glm::smoothstep(0.02f, 0.2f, -(0.1f * ocean + 2.2f * core + 0.12f));
        result.plateau = plateau_height(xz, core, ocean, seed, &result.flatness);
        return result;
    }

    /**
     * Temperature brought to sea level (callers subtract 6.5 deg C per km of height): -14 .. 34 deg C, 120 km features.
     * Plateaus heat the air above them: half of the lapse over their height is given back. level: the height of the
     * land without mountains and hills (the plateau and its swells).
     */
    inline float climate_temperature_sea(const glm::vec2 xz, const uint32_t seed, float *level = nullptr) {
        const float core = continent_core(xz, seed);
        float flatness;
        const float plateau = core > 0.08f ? plateau_height(xz, core, ocean_noise(xz, seed), seed, &flatness) : 0.0f;
        if (level) *level = plateau + plateau_swell(xz, plateau, seed);
        return 10.0f + 24.0f * std::clamp(fbm(glm::vec3(xz / CLIMATE_SCALE, 11.5f), 2, seed + 70u) * 2.0f, -1.0f, 1.0f) +
               0.00325f * plateau;
    }

    // highest terrain (m); the plateaus and the ranges on them share it
    inline constexpr float MAX_HEIGHT = 15000.0f;

    /**
     * m, how high the crests of the mountain ranges (250 km scale mask) may rise at xz: up to 4.5 km, in the cores of the
     * highest ranges 1.1 * MAX_HEIGHT. inland: 0 .. 1, range: 0 .. 1, the mask.
     */
    inline float range_size(const glm::vec2 xz, const float inland, const uint32_t seed, float *range) {
        const float r = fbm(glm::vec3(xz / 250000.0f, 14.5f), 3, seed + 80u) * 1.6f;
        *range = glm::smoothstep(0.05f, 0.45f, r) * inland;
        return *range * (4500.0f + (1.1f * MAX_HEIGHT - 4500.0f) * glm::smoothstep(0.55f, 0.85f, r));
    }

    /** Share of the ranges far enough from the ocean basins. ocean: Continent::ocean */
    inline float range_inland(const float ocean) { return glm::smoothstep(-0.05f, 0.3f, ocean); }

    /** m, the height of the land around xz as the wind of the weather feels it: plateaus and whole ranges, no single summit. */
    inline float barrier_height(const glm::vec2 xz, const uint32_t seed) {
        const Continent at = continent(xz, seed);
        const float inland = range_inland(at.ocean);
        float range;
        const float crests = inland > 0.0f ? range_size(xz, inland, seed, &range) : 0.0f;
        return at.plateau + 0.4f * crests * (1.0f - at.plateau / MAX_HEIGHT);
    }

    // where the weather comes from and drifts to: WIND_DIRECTION in wind.glsl
    inline constexpr glm::vec2 WIND_DIRECTION = {0.8f, 0.6f};

    /**
     * What the mountains do to the humidity: where the wind has to climb them, its clouds rain out, and behind them the air
     * is dry. The biomes, the rain and the clouds follow from the same humidity. -0.45 .. 0.35
     */
    inline float mountain_humidity(const glm::vec2 xz, const uint32_t seed) {
        constexpr float NEAR = 22000.0f, FAR = 50000.0f, FARTHEST = 85000.0f;
        const float here = barrier_height(xz, seed), before = barrier_height(xz - NEAR * WIND_DIRECTION, seed);

        // the farther behind the mountains, the more of the moisture is back
        const float crest = std::max(std::max(before - here, 0.85f * (barrier_height(xz - FAR * WIND_DIRECTION, seed) - here)),
                                     0.6f * (barrier_height(xz - FARTHEST * WIND_DIRECTION, seed) - here));
        const float dry = glm::smoothstep(300.0f, 1800.0f, crest);
        const float climb = std::max(barrier_height(xz + NEAR * WIND_DIRECTION, seed), here) - before;
        return 0.35f * glm::smoothstep(200.0f, 1200.0f, climb) * (1.0f - dry) - 0.45f * dry;
    }

    inline float climate_humidity(const glm::vec2 xz, const uint32_t seed) {
        return std::clamp(0.5f + 1.4f * fbm(glm::vec3(xz / CLIMATE_SCALE, 12.5f), 2, seed + 71u) + mountain_humidity(xz, seed), 0.0f, 1.0f);
    }

    /** Kind of the ground, -1: old, worn and full of limestone .. 1: young and volcanic. 180 km features. */
    inline float climate_geology(const glm::vec2 xz, const uint32_t seed) {
        return std::clamp(fbm(glm::vec3(xz / 180000.0f, 13.5f), 2, seed + 72u) * 2.0f, -1.0f, 1.0f);
    }

    /** The zones around one point, the nearest first (WORLD_SCALE_DESIGN.md, 4). */
    struct ZoneWeights {
        glm::vec2 centres[3];
        float weights[3]; // of the nearest: 1; more than 0 only near a border

        // m, how much farther away than the nearest centre
        float beyond[3];
    };

    /** Rows of zone centres, every second one shifted by half a zone: hexagons, not squares. */
    inline constexpr float ZONE_ROW = 0.8660254f;

    /** Centre of a zone (column, row) in the turned coordinates of zone_place. */
    inline glm::vec2 zone_centre(const glm::ivec2 cell, const uint32_t seed) {
        const uint32_t h = hash_lattice({cell.x, 13, cell.y}, seed + 73u);
        const glm::vec2 moved = 0.54f * glm::vec2(static_cast<float>(h & 1023u), static_cast<float>((h >> 10) & 1023u)) / 1023.0f - 0.27f;
        return (glm::vec2(static_cast<float>(cell.x) + 0.5f * static_cast<float>(cell.y & 1), static_cast<float>(cell.y) * ZONE_ROW) + moved) * ZONE_CELL;
    }

    /** The world turned by 33 degrees, so that no row of zones runs along an axis; zone_unturn goes back. */
    inline glm::vec2 zone_turn(const glm::vec2 v) { return {0.8387f * v.x - 0.5446f * v.y, 0.5446f * v.x + 0.8387f * v.y}; }

    inline glm::vec2 zone_unturn(const glm::vec2 v) { return {0.8387f * v.x + 0.5446f * v.y, -0.5446f * v.x + 0.8387f * v.y}; }

    /** xz among the zone centres: turned, and moved by up to about 6 km so that the borders wind. */
    inline glm::vec2 zone_place(const glm::vec2 xz, const uint32_t seed) {
        const glm::vec2 wide = {gradient_noise(glm::vec3(xz / 30000.0f, 14.5f), seed + 74u), gradient_noise(glm::vec3(xz / 30000.0f, 15.5f), seed + 74u)};
        const glm::vec2 fine = {fbm(glm::vec3(xz / 9000.0f, 16.5f), 2, seed + 75u), fbm(glm::vec3(xz / 9000.0f, 17.5f), 2, seed + 75u)};
        return zone_turn(xz) + wide * 9000.0f + fine * 4500.0f;
    }

    inline ZoneWeights zone_weights(const glm::vec2 xz, const uint32_t seed) {
        const glm::vec2 place = zone_place(xz, seed);
        const int32_t row = static_cast<int32_t>(std::floor(place.y / (ZONE_CELL * ZONE_ROW) + 0.5f));
        ZoneWeights zones = {};
        glm::vec3 nearest(1e9f);
        for (int32_t i = 0; i < 9; ++i) {
            const int32_t r = row + i / 3 - 1;
            const int32_t column = static_cast<int32_t>(std::floor(place.x / ZONE_CELL - 0.5f * static_cast<float>(r & 1) + 0.5f));
            const glm::vec2 centre = zone_centre({column + i % 3 - 1, r}, seed);
            const float d = glm::distance(place, centre);
            if (d < nearest.x) {
                nearest = {d, nearest.x, nearest.y};
                zones.centres[2] = zones.centres[1];
                zones.centres[1] = zones.centres[0];
                zones.centres[0] = centre;
            } else if (d < nearest.y) {
                nearest = {nearest.x, d, nearest.y};
                zones.centres[2] = zones.centres[1];
                zones.centres[1] = centre;
            } else if (d < nearest.z) {
                nearest.z = d;
                zones.centres[2] = centre;
            }
        }
        for (int32_t i = 0; i < 3; ++i) {
            zones.beyond[i] = nearest[i] - nearest.x;
            zones.weights[i] = 1.0f - glm::smoothstep(0.0f, ZONE_BORDER, zones.beyond[i]);
            zones.centres[i] = zone_unturn(zones.centres[i]);
        }
        return zones;
    }

    /** The biome of the zone with this centre. */
    inline climate::ZoneBiome zone_biome(const glm::vec2 centre, const uint32_t seed) {
        // thousands of points in a row ask for the same few zones
        struct Known {
            glm::vec2 centre = {};
            uint32_t seed = 0;
            bool filled = false;
            climate::ZoneBiome biome = {};
        };
        thread_local std::array<Known, 64> known = {};
        const glm::ivec2 cell = glm::ivec2(glm::floor(centre / (0.5f * ZONE_CELL)));
        Known &slot = known[static_cast<uint32_t>(cell.x + 13 * cell.y) % known.size()];
        if (!slot.filled || slot.centre != centre || slot.seed != seed) {
            float level;
            const float t = climate_temperature_sea(centre, seed, &level);
            slot = {.centre = centre, .seed = seed, .filled = true, .biome = climate::zone_biome_of(t, level, climate_humidity(centre, seed), climate_geology(centre, seed))};
        }
        return slot.biome;
    }

    /** What the zones do to the shape of the ground at one point. */
    struct ZoneGround {
        // of the zone the point lies in
        Biome biome = Biome::GRASSLAND;

        // 0 .. 1, how much of the biome's own relief is there: none at the border of the zone
        float fade = 0.0f;

        // shares of the swampy zones and of the calm ones (climate::calm)
        float swamp = 0.0f;
        float calm = 0.0f;
    };

    inline ZoneGround zone_ground(const glm::vec2 xz, const uint32_t seed) {
        // the difference of the distances to two centres changes by about 2 m per m walked: 1.5 km
        constexpr float RELIEF_FADE = 3000.0f;
        const ZoneWeights zones = zone_weights(xz, seed);
        ZoneGround ground = {.fade = 1.0f};
        float total = 0.0f;
        for (uint32_t i = 0; i < 3; ++i) {
            const bool nearby = i == 0 || (climate::shaped(ground.biome) && zones.beyond[i] < RELIEF_FADE);
            if (nearby || zones.weights[i] > 0.0f) {
                const climate::ZoneBiome zone = zone_biome(zones.centres[i], seed);
                if (i == 0) ground.biome = zone.biome;
                else if (zone.biome != ground.biome) ground.fade *= glm::smoothstep(0.0f, RELIEF_FADE, zones.beyond[i]);
                total += zones.weights[i];
                if (zone.swampy) ground.swamp += zones.weights[i];
                if (climate::calm(zone.biome)) ground.calm += zones.weights[i];
            }
        }
        ground.swamp /= total;
        ground.calm /= total;
        if (!climate::shaped(ground.biome)) ground.fade = 0.0f;
        return ground;
    }

    /** Swamps: the low ground of the swamp zones, near the base level. Shared by the terrain (flat hummocky relief with
     *  standing water at base + SWAMP_WATER_OFFSET) and the biome classification. share: of the swampy zones */
    inline float swamp_weight(const float base, const float share) {
        return share * (1.0f - glm::smoothstep(21.0f, 28.0f, base)) * glm::smoothstep(-0.5f, 1.0f, base);
    }
    inline constexpr float SWAMP_WATER_OFFSET = 0.15f;

    // m, between two heights that decide how steep the ground of a swamp is
    inline constexpr float SWAMP_SPAN = 8.0f;

    /** 0 .. 1, how much water stays on ground of this slope (m per m) of the base height: from a hillside it runs off. */
    inline float swamp_standing(const float slope) { return 1.0f - glm::smoothstep(0.03f, 0.08f, slope); }

    /** m, the standing water of a swamp; share: 0 .. 1 of it is there. It sinks into the hollows and then below the ground. */
    inline float swamp_level(const float base, const float share) { return base + glm::mix(-3.0f, SWAMP_WATER_OFFSET, share); }

    /** 0 .. 1, swamp_standing of the rule for the biome: upY of the ground with its hummocks. */
    inline float swamp_flat(const float upY) { return glm::smoothstep(0.90f, 0.96f, upY); }

    /**
     * Ridged multifractal (Musgrave), each octave weighted by the previous one. ~0 .. 1. roundness 0: sharp crests; the
     * larger, the rounder and the lower.
     */
    inline float ridged_noise(const glm::vec2 p, const uint32_t octaves, const uint32_t seed, const float roundness = 0.0f) {
        float sum = 0, amplitude = 0.5f, frequency = 1, weight = 1;
        for (uint32_t i = 0; i < octaves; ++i) {
            const float g = gradient_noise(glm::vec3(p * frequency, 13.5f + static_cast<float>(i)), seed + static_cast<uint32_t>(i)) * 1.4f;
            float n = 1.0f - std::sqrt(g * g + roundness * roundness);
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
        for (int32_t j = -1; j <= 1; ++j) {
            for (int32_t i = -1; i <= 1; ++i) {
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

    /** Height (0 .. 1) of a crest from ridged_noise: valley floors at 0, and no summit is cut off flat at the top. */
    inline float soften_crest(const float ridge) {
        const float x = std::max((ridge - 0.2f) / 0.6f, 0.0f);
        const float x2 = x * x;
        return x / std::sqrt(std::sqrt(1.0f + x2 * x2));
    }

    /**
     * Mountain ranges (250 km scale mask) with ridged crests (40 km): peaks ~4.5 km, the cores of the highest ranges up
     * to 15 km (extreme altitude). Only the peaks are steep: crests above ~8 km are sharp, below 2.5 km they are round.
     * Returns the added height; rugged (0 .. 1) is the share of steep rocky relief.
     */
    inline float mountain_range(const glm::vec2 xz, const float inland, const uint32_t seed, float *rugged) {
        constexpr float CREST = 40000.0f;
        float range;
        const float scale = range_size(xz, inland, seed, &range);
        if (range <= 0.0f) {
            *rugged = 0.0f;
            return 0.0f;
        }
        // bent lattice: else straight ridges run along it
        const glm::vec2 bent = xz + 11500.0f * glm::vec2(gradient_noise(glm::vec3(xz / 30000.0f, 3.5f), seed + 84u),
                                                        gradient_noise(glm::vec3(xz / 30000.0f, 7.5f), seed + 85u));
        const float coarse = ridged_noise(bent / CREST, 2, seed + 81u);
        const float high = glm::smoothstep(2500.0f, 8000.0f, std::pow(soften_crest(coarse), 1.5f) * scale);
        const float roundness = 0.25f * (1.0f - high);
        const float gain = 1.0f + 9.6f * roundness * roundness; // round crests are lower: keeps the mountain area
        const float crest = soften_crest(ridged_noise(bent / CREST, 7, seed + 81u, roundness) * gain);
        *rugged = range * crest * (0.35f + 0.65f * high);
        float height = std::pow(crest, 1.5f) * scale;
        // erosion: gullies down the flanks (slope from the coarse crest field), none on the crests and valley floors nor
        // where the slope turns around (peaks, basins: the stripes would fan out), shallow on low mountains
        if (height > 30.0f) {
            constexpr float E = 400.0f;
            const float cx = ridged_noise((bent + glm::vec2(E, 0.0f)) / CREST, 2, seed + 81u);
            const float cz = ridged_noise((bent + glm::vec2(0.0f, E)) / CREST, 2, seed + 81u);
            const glm::vec2 rise = glm::vec2(cx - coarse, cz - coarse) / E;
            const glm::vec2 g = rise * scale * 1.6f;
            const float slope = glm::length(g);
            const glm::vec2 along = g / std::max(slope, 1e-6f);
            const float gully = 0.75f * gully_noise(xz, along, 2400.0f, seed + 82u) +
                                0.25f * gully_noise(xz, along, 800.0f, seed + 83u);
            const float flank = glm::smoothstep(0.15f, 0.7f, slope) * glm::smoothstep(0.05f, 0.3f, crest) *
                                (1.0f - glm::smoothstep(0.85f, 1.0f, crest)) *
                                glm::smoothstep(0.35f, 1.1f, glm::length(rise) * CREST) * glm::mix(0.25f, 1.0f, high);
            height += (gully - 0.35f) * flank * (60.0f + 0.006f * height);
        }
        return std::max(height, 0.0f);
    }

    /** Land and shallow seas of 18 km: < -0.35 sea, > 0.6 the highest plains. The interior of a continent has no seas. */
    inline float continent_noise(const glm::vec2 xz, const Continent &at, const uint32_t seed) {
        return fbm(glm::vec3(xz / 18000.0f, 0.5f), 4, seed + 1u) * 1.6f + 0.4f * glm::smoothstep(0.15f, 0.6f, at.ocean);
    }

    /** Height of the plains (no hills or mountains) for a value c of continent_noise. */
    inline float plain_height(const float c) {
        return glm::mix(-45.0f, 6.0f, glm::smoothstep(-0.35f, -0.05f, c)) + glm::smoothstep(-0.05f, 0.6f, c) * 240.0f;
    }

    /** Low-frequency continental level (no hills or mountains): the plain the rivers run on. */
    inline float continent_level(const glm::vec2 xz, const Continent &at, const uint32_t seed) {
        return plain_height(continent_noise(xz, at, seed));
    }

    /**
     * Hills between the plains and the 3D noise: ridges and valleys 5 km apart (in some regions of 12 km) and knolls of
     * 1.4 km everywhere. c: continent_noise, relief: 0 .. 1, how hilly the place is.
     */
    inline float hills(const glm::vec2 xz, const float c, const uint32_t seed, float *relief) {
        *relief = 0.0f;
        const float land = glm::smoothstep(-0.15f, 0.1f, c);
        if (land <= 0.0f) return 0.0f;
        const float knolls = 0.5f + 0.8f * fbm(glm::vec3(xz / 1400.0f, 3.5f), 3, seed + 6u);
        const float inland = glm::smoothstep(-0.1f, 0.45f, c);
        if (inland > 0.0f) {
            const float e = fbm(glm::vec3(xz / 12000.0f, 1.5f), 3, seed + 2u) * 1.6f;
            const float ridge = 1.0f - std::abs(fbm(glm::vec3(xz / 5000.0f, 2.5f), 4, seed + 3u) * 1.6f);
            *relief = inland * (1.0f - glm::smoothstep(-0.3f, 0.5f, e)) * ridge * ridge;
        }
        return 170.0f * *relief + 40.0f * land * knolls;
    }

    /** Beaches: the land crosses the sea level six times as steeply as the plains around it, which are nearly level there. */
    inline float steepen_shore(const float land) {
        const float x = land / 1.2f;
        return land + 6.0f * x / std::sqrt(1.0f + x * x);
    }

    /**
     * Land surface before rivers and lakes, without the plateau's height (its swell included); level: the low-frequency
     * continental part (no hills, mountains or swell). at: the continental scale at xz or near it.
     */
    inline float raw_land(const glm::vec2 xz, const Continent &at, const uint32_t seed, float *mountain, float *level) {
        const float c = continent_noise(xz, at, seed);
        *level = plain_height(c);
        float relief, rugged;
        const float hill = hills(xz, c, seed, &relief);

        // ranges only inland, away from the ocean basins (a large-scale mask: the coast noise would cut them); lower on
        // the plateaus, which carry them up to the same MAX_HEIGHT
        const float range = mountain_range(xz, range_inland(at.ocean), seed, &rugged);
        const float swell = plateau_swell(xz, at.plateau, seed);
        float land = *level + hill + swell + range * (1.0f - (at.plateau + swell) / MAX_HEIGHT);
        land = steepen_shore(land);
        *mountain = std::max(0.35f * relief, rugged);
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
    inline constexpr float LAKE_CELL = 9000.0f;

    struct InlandWater {
        // CRATER: a lake in a volcano, LAVA: no water, the ground itself is molten there as far as the weight says
        enum Kind : uint32_t { NONE = 0, RIVER = 2, LAKE = 3, LAVA = 4, CRATER = 5 };
        float level = -1e9f;  // water surface height
        float weight = 0.0f;  // > 0: water surface drawn here (hidden where the carved ground is above the level)
        Kind kind = NONE;

        // 0 .. 1, at and near a river or a lake: the cliffs and the relief of the zones keep away from it
        float reach = 0.0f;

        // m/s, 0 in still water; LAVA: x: 0 .. 1, how far it has cooled into black rock
        glm::vec2 flow = {};

        // 0 .. 1, on and beside lava: no snow stays there
        float heat = 0.0f;
    };

    // cliffs: metres around their line where the wall can stand
    inline constexpr float CLIFF_REACH = 24.0f;

    // steps of a rock wall, one above the other
    inline constexpr int32_t WALL_STEPS = 3;

    /** Line of the cliffs at a point. */
    struct CliffLine {
        // m to the line, > 0 on the raised side; exact near the line only
        float distance = -1e9f;

        // the noise whose zero is the line, grows into the raised land
        float noise = 0.0f;

        // horizontal, away from the line into the raised land
        glm::vec2 inward = {1.0f, 0.0f};
    };

    /** A step of the land with a wall that may lean out (terrain_noise only moves the surface by a few metres). */
    struct Cliff {
        // m, ground at the foot, as if there were no cliff
        float low = 0.0f;

        // m the land is raised behind the line
        float rise = 0.0f;
        bool canyon = false;

        // the step of a river: a waterfall, the line is its lip and the raised side lies upstream
        bool fall = false;

        // m, height of the whole rock wall this is one step of; 0: no part of one
        float wall = 0.0f;
        CliffLine line = {};
    };

    /** m from the lip to the foot of the falling water. */
    inline float fall_reach(const float drop) { return std::sqrt(std::max(drop, 0.0f)); }

    /** Channel and valley of a river at a point. */
    struct RiverProfile {
        // m, the ground without the river
        float land;
        float halfWidth;

        // m to the centre line
        float t;
    };

    /** m by which the lip of a waterfall lies farther downstream here: no straight edge. */
    inline float lip_shift(const glm::vec2 xz, const uint32_t seed) {
        return 7.0f * gradient_noise(glm::vec3(xz / 17.0f, 26.5f), seed + 171u) +
               2.5f * gradient_noise(glm::vec3(xz / 5.0f, 27.5f), seed + 172u);
    }

    /** m to the rim of the valley, at most 334: the deeper the river cut into the land, the wider. */
    inline float river_valley(const RiverProfile &river, const float level) {
        return 1.6f * river.halfWidth + 6.0f + std::min(2.2f * std::abs(river.land - level), 270.0f);
    }

    /** 0 .. 1: at the source the bed rises out of the water and the valley closes. */
    inline float river_open(const float halfWidth) { return glm::smoothstep(0.3f, 1.5f, halfWidth); }

    /** Bed and banks of a river of this level. */
    inline float river_bed(const RiverProfile &river, const float level) {
        const float x = river.t / river.halfWidth;
        const float depth = 1.5f + 0.07f * river.halfWidth;
        const float h = river.t < river.halfWidth
                            ? level + 0.4f - depth * (1.0f - x * x)
                            : level + 0.4f + (river.land - level - 0.4f) * glm::smoothstep(river.halfWidth, river_valley(river, level), river.t);
        return glm::mix(river.land, h, river_open(river.halfWidth));
    }

    /** The lake that may lie in a square of LAKE_CELL; false: none there. */
    inline bool lake_in_cell(const glm::ivec2 cell, const uint32_t seed, glm::vec2 &centre, float &radius) {
        const uint32_t h = hash_lattice({cell.x, 9, cell.y}, seed + 95u);
        centre = (glm::vec2(cell) + 0.32f + 0.36f * glm::vec2(static_cast<float>((h >> 8) & 255u), static_cast<float>((h >> 16) & 255u)) / 255.0f) *
                 LAKE_CELL;
        radius = 150.0f + 400.0f * static_cast<float>((h >> 24) & 15u) / 15.0f;
        return (h & 255u) < 128u;
    }

    /**
     * 0 .. 1 in a lake, 1 on its shore, beyond it farther by 1 with every radius. Basins that run into each other in a row that
     * bends, with bays; the shore follows the ground h: it draws back from hills and reaches into hollows.
     */
    inline float lake_shape(const glm::vec2 xz, const Lake &lake, const float h, const uint32_t seed) {
        glm::vec2 p = (xz - lake.centre) / lake.radius;
        const uint32_t dice = hash_lattice({static_cast<int32_t>(std::floor(lake.centre.x)), 28, static_cast<int32_t>(std::floor(lake.centre.y))}, seed + 184u);
        const auto roll = [dice](const uint32_t shift) { return static_cast<float>((dice >> shift) & 63u) / 63.0f; };

        // the noise of every lake from another place
        const glm::vec2 from = 40.0f * glm::vec2(roll(0), roll(6));
        const glm::vec2 wide = 1.4f * p + from, fine = 3.4f * p + from;
        p += 0.42f * glm::vec2(gradient_noise(glm::vec3(wide, 25.5f), seed + 96u), gradient_noise(glm::vec3(wide, 27.5f), seed + 96u)) +
             0.20f * glm::vec2(gradient_noise(glm::vec3(fine, 26.5f), seed + 97u), gradient_noise(glm::vec3(fine, 28.5f), seed + 97u));

        // the middle basin is long, one more lies at each of its ends
        const float a = 6.2831853f * roll(12), b = a + 2.2f + 1.9f * roll(18);
        const glm::vec2 along = {std::cos(a), std::sin(a)}, other = {std::cos(b), std::sin(b)};
        const float size = 0.18f + 0.22f * roll(24);
        const float middle = glm::length(glm::vec2(glm::dot(p, along) * 0.72f, glm::dot(p, glm::vec2(-along.y, along.x)) * 1.15f)) - 0.52f;
        const float first = glm::distance(p, 0.68f * along) - size;
        const float second = glm::distance(p, 0.62f * other) - (0.52f - size);
        const auto join = [](const float x, const float y) {
            const float bend = std::max(0.3f - std::abs(x - y), 0.0f);
            return std::min(x, y) - bend * bend / 1.2f;
        };
        const float shore = join(join(middle, first), second) + std::min(0.10f, 14.0f / lake.radius) * gradient_noise(glm::vec3(xz / 45.0f, 26.5f), seed + 97u);
        return std::max(1.0f + shore + glm::clamp((h - lake.level - 10.0f) / 90.0f, -0.12f, 0.16f), 0.0f);
    }

    /** Basin and shore of a lake, carved into the ground h. */
    inline float carve_lake(const glm::vec2 xz, const Lake &lake, float h, const uint32_t seed, InlandWater &water) {
        float r = glm::distance(xz, lake.centre) / lake.radius;

        // open ground around the lake, for the cliffs and the relief of the zones
        water.reach = std::max(water.reach, 1.0f - glm::smoothstep(1.3f, 3.0f, r));
        if (r >= 2.2f) return h;
        r = lake_shape(xz, lake, h, seed);
        if (r >= 1.6f) return h;
        if (r < 1.0f) h = std::min(h, lake.level - (2.0f + lake.radius * 0.035f) * (1.0f - r * r) + 0.3f * glm::smoothstep(0.8f, 1.0f, r));
        else {
            // the shore: a graded beach and a dam where the ground is lower than the water
            const float beach = lake.level + 0.3f + (r - 1.0f) * lake.radius * 0.05f;
            const float upper = glm::mix(lake.level + 0.3f, h, glm::smoothstep(1.0f, 1.45f, r));
            const float lower = std::min(beach, h + 8.0f) - glm::smoothstep(1.3f, 1.6f, r) * 1000.0f;
            h = std::max(std::min(h, upper), lower);
        }
        const float weight = 1.0f - glm::smoothstep(1.0f, 1.3f, r);
        if (weight > water.weight) {
            water.level = lake.level;
            water.weight = weight;
            water.kind = InlandWater::LAKE;
        }
        return h;
    }

    /** m by which the winding channels lie beside the straight pieces of the net. */
    inline glm::vec2 channel_warp(const glm::vec2 xz, const uint32_t seed) {
        return 14.0f * glm::vec2(gradient_noise(glm::vec3(xz / 120.0f, 22.5f), seed + 91u), gradient_noise(glm::vec3(xz / 120.0f, 23.5f), seed + 92u));
    }

    /** The nearest point of a channel. */
    struct ChannelPoint {
        // m to the centre line
        float t = 1e9f;
        float halfWidth = 1.0f;
        float level = 0.0f;

        // ChannelSegment
        float lip = 1e6f;
        float upper = 0.0f;
        float lower = 0.0f;

        // against the flow, unit length
        glm::vec2 upstream = {1.0f, 0.0f};

        // m/s
        float speed = 0.0f;
    };

    /** m/s, of the water of a river that falls slope m per m. */
    inline float river_speed(const float slope) { return 0.3f + 14.0f * std::sqrt(std::max(slope, 0.0f)); }

    inline ChannelPoint nearest_on(const ChannelSegment &segment, const glm::vec2 xz, const glm::vec2 warp = {}) {
        // from the start of the piece: far from the origin the sum of place and warp would be rounded
        const glm::vec2 at = (xz - segment.from) + warp;
        const glm::vec2 d = segment.to - segment.from;
        const float square = std::max(glm::dot(d, d), 1e-4f);
        const float u = glm::clamp(glm::dot(at, d) / square, 0.0f, 1.0f);
        return {.t = glm::distance(at, u * d),
                .halfWidth = glm::mix(segment.halfWidth.x, segment.halfWidth.y, u),
                .level = glm::mix(segment.level.x, segment.level.y, u),
                .lip = glm::mix(segment.lip.x, segment.lip.y, u),
                .upper = segment.upper,
                .lower = segment.lower,
                .upstream = -d / std::sqrt(square),
                .speed = river_speed((segment.level.x - segment.level.y) / std::sqrt(square))};
    }

    /** The channels around a point, one after the other. */
    struct ChannelSum {
        // m, the deepest cut
        float cut = 0.0f;

        // 0 .. 1, in the bed of a channel: the one farthest inside and the next one
        float inside = 0.0f;
        float insideNext = 0.0f;

        // m, the beds of these two against the land: the valley of a deeper channel does not cut them away
        float own = 0.0f;
        float ownNext = 0.0f;

        // m, the ground filled up under the first and its banks, and the highest bank of the others. No channel fills the bed of another
        float fill = 0.0f;
        float bank = 0.0f;

        // m, the bed under the water found so far
        float bed = 0.0f;

        // the water of the channel with the deepest bed
        float deepLevel = 0.0f;
        float deepWeight = 0.0f;
        Cliff deepFall = {};
    };

    /** Adds the bed of a channel to the sum; the one with the most water becomes water and fall (its low is not set). */
    inline void add_channel(const ChannelPoint &at, const float land, const float lipShift, ChannelSum &sum, InlandWater &water, Cliff &fall) {
        const RiverProfile river = {.land = land, .halfWidth = at.halfWidth, .t = at.t};
        const float open = river_open(at.halfWidth);
        const float rim = river_valley(river, at.level);

        // no other cliffs along the river: they would cut its valley
        water.reach = std::max(water.reach, open * (1.0f - glm::smoothstep(rim, rim + 150.0f, at.t)));
        if (at.t >= rim + 20.0f) return;
        float surface = at.level, rise = 0.0f, bed;
        const float lip = at.lip + lipShift;
        if (std::abs(at.lip) < 40.0f) {
            // the waterfall: a step of the bed, and the pool the water digs. Above or below the lip
            // by the level, not by the sign of lip: that is 0 at the end of both pieces that meet there
            const bool above = at.level > 0.5f * (at.upper + at.lower);
            const float upper = above ? at.level : at.upper, lower = above ? at.lower : at.level;
            const float pool = (lip + 9.0f) / 8.0f;
            const float dug = at.t < at.halfWidth ? 0.12f * (upper - lower) * std::exp(-pool * pool) * (1.0f - at.t / at.halfWidth) : 0.0f;
            bed = river_bed(river, lower) - dug;
            rise = std::max(river_bed(river, upper) - bed, 0.0f);
            bed += rise * glm::smoothstep(-4.0f, 4.0f, lip);
            const float fallen = glm::clamp(-lip / fall_reach(upper - lower), 0.0f, 1.0f);

            // beside the river nothing falls: below the lip there is only the lower water
            const float beside = glm::smoothstep(at.halfWidth, at.halfWidth + 3.0f, at.t) * (1.0f - glm::smoothstep(-4.0f, 4.0f, lip));
            surface = glm::mix(upper, lower, std::max(fallen * fallen, beside));
        } else {
            bed = river_bed(river, at.level);
        }
        const bool deepest = bed - land < sum.cut;
        sum.cut = std::min(sum.cut, bed - land);
        const float own = open * (1.0f - glm::smoothstep(at.halfWidth, 2.0f * at.halfWidth + 4.0f, at.t)), filled = std::max(bed - land, 0.0f);
        if (own > sum.inside) {
            sum.insideNext = sum.inside;
            sum.ownNext = sum.own;
            sum.bank = std::max(sum.bank, sum.fill);
            sum.inside = own;
            sum.own = bed - land;
            sum.fill = filled;
        } else {
            // two rivers as far inside: the lower bed
            if (own >= sum.insideNext) sum.ownNext = own > sum.insideNext ? bed - land : std::min(sum.ownNext, bed - land);
            sum.insideNext = std::max(sum.insideNext, own);
            sum.bank = std::max(sum.bank, filled);
        }

        // where the land is lower than the water only the bank holds it: no water behind that
        const float edge = glm::mix(at.halfWidth + 3.0f, river_valley(river, surface), glm::smoothstep(-0.5f, 1.0f, land - surface));
        const float weight = open * (1.0f - glm::smoothstep(at.halfWidth, edge, at.t)) * glm::smoothstep(0.0f, 1.5f, land);
        const Cliff step = {.rise = rise, .fall = true, .line = {.distance = lip, .inward = at.upstream}};
        if (deepest) {
            sum.deepLevel = surface;
            sum.deepWeight = weight;
            sum.deepFall = step;
        }
        if (weight > water.weight) {
            water.level = surface;
            water.weight = weight;
            water.kind = InlandWater::RIVER;
            sum.bed = bed;
            fall = step;
        }
    }

    /** m, the lowest bed of the channels within radius (m) of a point; far above the ground without one. */
    inline float lowest_bed(const glm::vec2 xz, const float radius, const uint32_t seed) {
        float lowest = 1e9f;
        const WaterNearby nearby = water_nearby(xz, seed);
        for (const uint32_t number: nearby.channels) {
            const ChannelSegment &segment = nearby.tile->segments[number];
            const ChannelPoint at = nearest_on(segment, xz);

            // 20: channel_warp
            if (at.t > radius + at.halfWidth + 20.0f) continue;
            const bool falls = std::min(std::abs(segment.lip.x), std::abs(segment.lip.y)) < 100.0f;
            const float pool = falls ? 0.12f * (segment.upper - segment.lower) : 0.0f;
            const float level = falls ? std::min(segment.level.y, segment.lower) : segment.level.y;
            lowest = std::min(lowest, level - 2.0f - 0.07f * at.halfWidth - pool);
        }
        return lowest;
    }

    /** The streams, rivers and lakes of the net (Drainage.hpp) carved into the land. fall: rise > 0 at a waterfall. */
    inline float carve_water(const glm::vec2 xz, const float land, const uint32_t seed, InlandWater &water, Cliff &fall) {
        water = {};
        fall = {};
        const WaterNearby nearby = water_nearby(xz, seed);
        float h = land;
        for (const uint32_t lake: nearby.lakes) h = carve_lake(xz, nearby.tile->lakes[lake], h, seed, water);
        if (nearby.channels.empty()) return h;

        // no banks in a lake or in the sea: they would run through it as shoals
        const float shore = (1.0f - water.weight) * glm::smoothstep(0.0f, 1.5f, h);
        const glm::vec2 warp = channel_warp(xz, seed);
        const float shift = lip_shift(xz, seed);
        ChannelSum sum = {.bed = h};
        ChannelPoint nearest;
        uint32_t channel = ~0u;

        // the mean of the pieces around: it turns gently from one to the next
        glm::vec2 flow = {};
        float pieces = 0.0f;
        const float lake = water.weight;
        for (size_t i = 0; i <= nearby.channels.size(); ++i) {
            // behind the last piece of a channel
            const bool end = i == nearby.channels.size();
            const ChannelSegment segment = end ? ChannelSegment{} : nearby.tile->segments[nearby.channels[i]];
            if ((end || segment.channel != channel) && nearest.t < 1e8f) {
                add_channel(nearest, h, shift, sum, water, fall);
                nearest = {};
            }
            if (!end) {
                const ChannelPoint here = nearest_on(segment, xz, warp);
                if (here.t < nearest.t) nearest = here;
                channel = segment.channel;
                const float near = 1.0f / (1.0f + 0.01f * here.t * here.t);
                flow -= near * near * here.speed * here.upstream;
                pieces += near * near;
            }
        }
        water.flow = flow * ((1.0f - lake) / std::max(pieces, 1e-9f));
        const float low = std::min(sum.fill, sum.bank);
        const float own = std::min(glm::mix(sum.own, std::min(sum.own, sum.ownNext), sum.insideNext), 0.0f);
        const float cut = glm::mix(sum.cut, std::max(sum.cut, own), sum.inside);
        const float carved = h + cut + std::max(glm::mix(sum.fill, low, sum.insideNext), glm::mix(sum.bank, low, sum.inside)) * shore;

        // the valley of a deeper channel has cut the bed away: the water would hang in the air
        if (water.weight > 0.0f && sum.cut < 0.0f && carved < sum.bed - 2.0f) {
            water.level = sum.deepLevel;
            water.weight = sum.deepWeight;
            water.kind = InlandWater::RIVER;
            fall = sum.deepFall;
        }
        return carved;
    }

    /** Distance (m, roughly) to a line that winds over scale metres: straight when seen from nearby. slice: which line. */
    inline float long_line_distance(const glm::vec2 xz, const float scale, const float slice, const uint32_t seed) {
        return std::abs(fbm(glm::vec3(xz / scale, slice), 2, seed)) * scale * 0.7f;
    }

    /**
     * Underwater volcanoes of one size class, above the sea floor: at most one per square of cell metres, anywhere in it.
     * crowd: 0 .. 1, share of the squares that have one, tallest: height (m) of the highest. Few are large; they are
     * stretched and lobed, some have a crater and some a flat top.
     */
    inline float seamount_layer(const glm::vec2 xz, const float cell, const float crowd, const float tallest, const uint32_t seed) {
        const float lobes = 1.0f + 0.7f * fbm(glm::vec3(xz / (cell * 0.16f), 7.5f), 3, seed + 1u);

        // no foot is wider than half a square: only the four nearest squares reach here
        const glm::ivec2 first = glm::ivec2(glm::floor(xz / cell - 0.5f));
        float highest = 0.0f;
        for (uint32_t i = 0; i < 4; ++i) {
            const glm::ivec2 square = first + glm::ivec2(i & 1, i >> 1);
            const uint32_t h = hash_lattice({square.x, 11, square.y}, seed);
            const uint32_t k = hash_lattice({square.x, 12, square.y}, seed);
            const glm::vec2 centre =
                    (glm::vec2(square) + glm::vec2(static_cast<float>(h & 1023u), static_cast<float>((h >> 10) & 1023u)) / 1023.0f) * cell;
            const float chance = static_cast<float>((h >> 20) & 1023u) / 1023.0f;
            const float size = static_cast<float>(k & 1023u) / 1023.0f;
            const float angle = static_cast<float>((k >> 10) & 1023u) * 0.0030709f;
            const float stretch = 1.0f + 0.9f * static_cast<float>((k >> 20) & 63u) / 63.0f;
            const float top = 0.55f + 0.6f * static_cast<float>((k >> 26) & 63u) / 63.0f;
            const glm::vec2 o = xz - centre;
            const glm::vec2 along = {std::cos(angle), std::sin(angle)};
            const glm::vec2 q = {glm::dot(o, along), (o.y * along.x - o.x * along.y) * stretch};
            const float r = glm::length(q) / (cell * (0.12f + 0.22f * size) * std::clamp(lobes, 0.45f, 1.45f));
            if (chance < crowd && r < 1.0f) {
                // steeper toward the top, level at the foot
                const float cone = (1.0f - r) * (1.0f - r) * (1.0f + 0.4f * r);
                const float crater = top > 0.85f ? 0.08f * (1.0f - glm::smoothstep(0.0f, 0.09f, r)) : 0.0f;
                // lower where the crowd thins out: a volcano on that line is not cut in half
                const float grown = glm::smoothstep(0.0f, 0.12f, crowd - chance);
                highest = std::max(highest, grown * tallest * (0.12f + 0.88f * size * size * size) * (std::min(cone, top) - crater));
            }
        }
        return highest;
    }

    /** Height of the underwater volcanoes above the sea floor: in chains and swarms, few elsewhere; the highest are islands. */
    inline float seamount(const glm::vec2 xz, const uint32_t seed) {
        const float chain = 1.0f - glm::smoothstep(20000.0f, 110000.0f, long_line_distance(xz, 900000.0f, 11.5f, seed + 48u));
        const float swarm = glm::smoothstep(0.12f, 0.4f, fbm(glm::vec3(xz / 260000.0f, 12.5f), 2, seed + 49u));
        const float crowd = std::max(chain, swarm);
        return std::max(seamount_layer(xz, 70000.0f, 0.10f + 0.65f * crowd, 7000.0f, seed + 100u),
                        seamount_layer(xz, 19000.0f, 0.09f + 0.6f * crowd, 1800.0f, seed + 104u));
    }

    /**
     * Height of the deep sea floor: plains at 4.5 - 6 km, mid-ocean ridges (400 km wide, a rift along the crest) and
     * trenches to MAX_OCEAN_DEPTH along lines of thousands of km, and volcanoes. inner: 0 at the foot of the continents.
     */
    inline float ocean_floor(const glm::vec2 xz, const float inner, const uint32_t seed) {
        float depth = 5200.0f + 1100.0f * fbm(glm::vec3(xz / 400000.0f, 7.5f), 2, seed + 41u);
        const float axis = long_line_distance(xz, 2600000.0f, 9.5f, seed + 45u);
        const float swell = std::max(1.0f - axis / 200000.0f, 0.0f);
        const float rift = std::max(1.0f - axis / 9000.0f, 0.0f);
        depth -= inner * (2400.0f * swell * swell - 1300.0f * rift);
        const float groove = std::max(1.0f - long_line_distance(xz, 1700000.0f, 8.5f, seed + 42u) / 45000.0f, 0.0f);
        const float open = glm::smoothstep(-0.05f, 0.1f, fbm(glm::vec3(xz / 1500000.0f, 10.5f), 2, seed + 46u));
        depth += (Constants::MAX_OCEAN_DEPTH - depth) * groove * std::sqrt(groove) * open * inner;
        return seamount(xz, seed) * (1.0f - groove) * inner - depth;
    }

    // m, side of the squares that hold one large volcano each at most
    inline constexpr float VOLCANO_CELL = 11000.0f;

    /** 0 .. 1 from some bits of a random number. */
    inline float dice_share(const uint32_t dice, const uint32_t shift, const uint32_t mask) {
        return static_cast<float>((dice >> shift) & mask) / static_cast<float>(mask);
    }

    /** m from a point to the nearest lake that may lie around it, at most VOLCANO_CELL. */
    inline float room_beside_lakes(const glm::vec2 xz, const uint32_t seed) {
        const glm::ivec2 own = glm::ivec2(glm::floor(xz / LAKE_CELL));
        float room = VOLCANO_CELL;
        for (int32_t i = 0; i < 9; ++i) {
            glm::vec2 lake;
            float radius;
            if (lake_in_cell(own + glm::ivec2(i % 3 - 1, i / 3 - 1), seed, lake, radius)) {
                room = std::min(room, glm::distance(xz, lake) - 1.6f * radius);
            }
        }
        return room;
    }

    /** Middle and radius of the volcano of a square: the one of three random places that is farthest from the lakes. */
    inline float volcano_place(const glm::ivec2 square, const uint32_t seed, glm::vec2 &centre) {
        const float widest = 1900.0f + 2300.0f * dice_share(hash_lattice({square.x, 29, square.y}, seed + 180u), 0u, 255u);
        float room = -1.0f;
        centre = glm::vec2(1e9f);
        for (uint32_t i = 0; i < 3; ++i) {
            const uint32_t h = hash_lattice({square.x, 32 + i, square.y}, seed + 180u);
            const glm::vec2 place = (glm::vec2(square) + glm::vec2(dice_share(h, 0u, 1023u), dice_share(h, 10u, 1023u))) * VOLCANO_CELL;
            const float beside = room_beside_lakes(place, seed) / 1.3f;

            // far enough is enough: the first of those
            if (beside > room && room < widest) {
                room = beside;
                centre = place;
            }
        }
        return std::min(room, widest);
    }

    // what the crater of a large volcano holds
    inline constexpr uint32_t CRATER_DRY = 0u;
    inline constexpr uint32_t CRATER_LAKE = 1u;
    inline constexpr uint32_t CRATER_LAVA = 2u;

    // the lake or the lava fills the crater as far as CRATER_POND of the way to its rim, the ground is shaped up to CRATER_REACH
    inline constexpr float CRATER_POND = 0.62f;
    inline constexpr float CRATER_REACH = 1.8f;

    // m from the lava at which the ground is as cold as elsewhere
    inline constexpr float LAVA_WARMTH = 75.0f;

    // the streams have cut through the rim: their bed falls this much per m from the lava in the crater until the flank is lower
    inline constexpr float CHANNEL_FALL = 0.05f;

    /** The large volcano at a point. */
    struct Volcano {
        // m, a crater that holds something is left out: crater_ground
        float relief = 0.0f;

        // 0 .. 1, where lava flows down the flank
        float lava = 0.0f;

        // 0 .. 1, how far that lava has cooled
        float cooled = 0.0f;

        // 0 .. 1, the notch of that lava in the rim: crater_channel
        float channel = 0.0f;

        // 0 .. 1, on and beside that lava
        float heat = 0.0f;

        // CRATER_DRY too where no crater is near
        uint32_t kind = CRATER_DRY;

        // way from the middle of the crater to its rim, 1: on the rim
        float share = 1e9f;

        // of the crater, m
        glm::vec2 centre = {};
        float rim = 0.0f;
        float depth = 0.0f;
        float radius = 1.0f;
    };

    /**
     * 0 .. 1: the lava of an active volcano, one to four winding streams from the lava in the crater down the flank. side: direction
     * from the middle, away: m, r: share of the way to the foot, mouth: that of the rim, dice: of the volcano. bank: m, the walls
     * of cooled lava beside them; beside: 0 .. 1, no ravines there; cooled, channel, heat: of Volcano.
     */
    inline float lava_streams(const glm::vec2 side, const float away, const float r, const float mouth, const uint32_t dice, float &bank, float &beside, float &cooled, float &channel, float &heat) {
        const uint32_t count = 1 + ((dice >> 8) & 3u);
        float lava = 0.0f;
        for (uint32_t j = 0; j < count; ++j) {
            const uint32_t h = hash_lattice({static_cast<int32_t>(j), 36, static_cast<int32_t>(dice >> 12)}, dice);
            const float slice = static_cast<float>(j) + 0.5f;
            const float bend = 0.55f * gradient_noise(glm::vec3(2.3f * r, slice, 44.5f), dice) + 0.09f * gradient_noise(glm::vec3(11.0f * r, slice, 45.5f), dice);
            const float angle = 6.2831853f * dice_share(h, 0u, 1023u) + bend;
            const glm::vec2 way = {std::cos(angle), std::sin(angle)};
            const float end = mouth + (1.0f - mouth) * (0.35f + 0.5f * dice_share(h, 10u, 255u));
            const float run = glm::smoothstep(mouth * 0.45f, mouth * 0.58f, r) * (1.0f - glm::smoothstep(end - 0.12f, end, r));
            const float width = (9.0f + 20.0f * dice_share(h, 18u, 255u)) * (0.7f + r) * run;
            if (width > 2.0f && glm::dot(side, way) > 0.0f) {
                const float x = std::abs(side.x * way.y - side.y * way.x) * away / width;
                const float molten = 1.0f - glm::smoothstep(0.75f, 1.15f, x);
                if (molten > lava) {
                    // black toward its end, and along its edges sooner than in the middle
                    const float gone = glm::clamp((r - mouth) / (end - mouth), 0.0f, 1.0f);
                    lava = molten;
                    cooled = std::min(glm::smoothstep(0.30f, 0.92f, gone) + 0.5f * x * x * glm::smoothstep(0.1f, 0.6f, gone), 1.0f);
                }
                bank = std::max(bank, 0.13f * width * glm::smoothstep(0.9f, 1.5f, x) * (1.0f - glm::smoothstep(1.5f, 3.2f, x)));
                beside = std::max(beside, run * (1.0f - glm::smoothstep(2.5f, 6.0f, x)));
                channel = std::max(channel, 1.0f - glm::smoothstep(1.3f, 4.0f, x));

                // the black end is still warm
                const float glow = 1.0f - 0.6f * glm::smoothstep(0.3f, 0.92f, glm::clamp((r - mouth) / (end - mouth), 0.0f, 1.0f));
                heat = std::max(heat, glow * std::min(2.0f * run, 1.0f) * (1.0f - glm::smoothstep(3.0f, LAVA_WARMTH, (x - 1.0f) * width)));
            }
        }
        return lava;
    }

    /**
     * The large volcanoes: at most one per square, anywhere in it, few where the crowd is thin. Two random numbers of its own
     * make each one a wide shield or a steep cone, round or long, with a small crater or a caldera whose rim may have fallen on
     * one side, and give it its own ravines. A third says what the
     * crater holds: a lake, lava or nothing. Up to 1200 m high; none reaches another lake.
     */
    inline Volcano great_volcano(const glm::vec2 xz, const uint32_t seed) {
        const float crowd = glm::clamp(0.75f + 0.6f * gradient_noise(glm::vec3(xz / 34000.0f, 40.5f), seed + 180u), 0.5f, 1.0f);
        const float uneven = 0.14f * gradient_noise(glm::vec3(xz / 1100.0f, 40.5f), seed + 180u);

        // no foot is wider than half a square: only the four nearest squares reach here
        const glm::ivec2 first = glm::ivec2(glm::floor(xz / VOLCANO_CELL - 0.5f));
        Volcano volcano;
        for (uint32_t i = 0; i < 4; ++i) {
            const glm::ivec2 square = first + glm::ivec2(i & 1, i >> 1);
            const uint32_t h = hash_lattice({square.x, 14, square.y}, seed + 180u);
            const uint32_t k = hash_lattice({square.x, 29, square.y}, seed + 180u);
            const uint32_t t = hash_lattice({square.x, 31, square.y}, seed + 180u);
            const float chance = dice_share(h, 20u, 1023u);
            glm::vec2 centre = glm::vec2(1e9f);
            const float radius = chance < crowd ? volcano_place(square, seed, centre) : 0.0f;
            const glm::vec2 o = xz - centre;
            const float away = glm::length(o);
            if (radius > 800.0f && away < 0.5f * VOLCANO_CELL) {
                const float form = dice_share(k, 8u, 63u), wide = dice_share(k, 14u, 63u);

                // the direction of the long axis is also that of the fallen side
                const float angle = 6.2831853f * dice_share(k, 20u, 63u), stretch = 1.0f + 0.8f * dice_share(k, 26u, 63u);
                const glm::vec2 along = {std::cos(angle), std::sin(angle)};
                const glm::vec2 q = {glm::dot(o, along), (o.y * along.x - o.x * along.y) * stretch};
                const glm::vec2 side = o / std::max(away, 1.0f);
                const float lobes = glm::clamp(1.0f + 0.45f * gradient_noise(glm::vec3(1.2f * side, 3.5f), k) + uneven, 0.75f, 1.3f);
                const float r = glm::length(q) / (radius * lobes);
                if (r < 1.0f) {
                    const float holds = dice_share(t, 0u, 255u);
                    const uint32_t kind = crowd - chance < 0.075f ? CRATER_DRY : holds < 0.36f ? CRATER_LAVA : holds < 0.70f ? CRATER_LAKE : CRATER_DRY;
                    const float mouth = std::max(0.045f + 0.30f * wide * wide * wide, kind == CRATER_DRY ? 0.0f : 150.0f / radius);
                    const float bend = 0.45f + 0.45f * form;
                    const float cone = 1.0f - std::max(r, mouth);

                    // m; a wide crater is a caldera with a level floor
                    const float height = (0.12f + 0.17f * form) * radius / std::sqrt(stretch);
                    const float depth = std::min(0.4f * mouth * radius / stretch, 0.35f * height);
                    const float fallen = kind != CRATER_DRY ? 0.0f : std::max(3.0f * dice_share(h, 8u, 15u) - 2.0f, 0.0f) * glm::smoothstep(0.2f, 0.9f, glm::dot(side, along)) *
                                         (1.0f - glm::smoothstep(mouth, 3.5f * mouth, r));
                    const float crater = depth * std::max(1.0f - glm::smoothstep(0.35f * mouth, mouth, r), fallen);
                    const float ravine = std::abs(gradient_noise(glm::vec3(side * (3.0f + 4.5f * dice_share(h, 4u, 15u)), 41.5f + 3.0f * r), h));

                    // the ravines end at the streams of lava
                    float bank = 0.0f, beside = 0.0f, cooled = 0.0f, channel = 0.0f, heat = 0.0f;
                    const float lava = kind == CRATER_LAVA ? lava_streams(side, away, r, mouth, t, bank, beside, cooled, channel, heat) : 0.0f;
                    const float flank = (1.0f - beside) * (0.10f + 0.32f * dice_share(h, 0u, 15u)) * (ravine - 0.2f) * glm::smoothstep(mouth, mouth + 0.3f, r) * cone;

                    // lower where the crowd thins out: a volcano on that line is not cut in half
                    const float grown = glm::smoothstep(0.0f, 0.15f, crowd - chance);
                    const float whole = grown * (height * (cone * (1.0f - bend + bend * cone) + flank) + bank);
                    const float relief = kind == CRATER_DRY ? whole - grown * crater : whole;
                    volcano.relief = std::max(volcano.relief, relief);
                    if (kind != CRATER_DRY && r / mouth < volcano.share) {
                        volcano.kind = kind;
                        volcano.lava = lava * glm::smoothstep(0.4f, 0.6f, grown);
                        volcano.cooled = cooled;
                        volcano.channel = channel;
                        volcano.heat = heat * glm::smoothstep(0.4f, 0.6f, grown);
                        volcano.share = r / mouth;
                        volcano.centre = centre;
                        volcano.rim = grown * height * (1.0f - mouth) * (1.0f - bend * mouth);
                        volcano.depth = grown * depth;
                        volcano.radius = mouth * radius;
                    }
                }
            }
        }
        return volcano;
    }

    /** Swarms of small cones of cinders, 30 - 250 m high, each with a random number of its own. */
    inline float cinder_cone_relief(const glm::vec2 xz, const uint32_t seed) {
        constexpr float CELL = 2100.0f;
        const float swarm = 0.75f * glm::smoothstep(-0.05f, 0.4f, gradient_noise(glm::vec3(xz / 9000.0f, 42.5f), seed + 180u));
        if (swarm <= 0.0f) return 0.0f;
        const float uneven = 1.0f + 0.3f * gradient_noise(glm::vec3(xz / 600.0f, 42.5f), seed + 180u);
        const glm::ivec2 first = glm::ivec2(glm::floor(xz / CELL - 0.5f));
        float highest = 0.0f;
        for (uint32_t i = 0; i < 4; ++i) {
            const glm::ivec2 square = first + glm::ivec2(i & 1, i >> 1);
            const uint32_t h = hash_lattice({square.x, 30, square.y}, seed + 180u);
            const glm::vec2 centre = (glm::vec2(square) + glm::vec2(dice_share(h, 0u, 255u), dice_share(h, 8u, 255u))) * CELL;
            const float chance = dice_share(h, 16u, 63u), size = dice_share(h, 22u, 31u), form = dice_share(h, 27u, 31u);
            const float radius = 170.0f + 580.0f * size * size;
            const float r = glm::distance(xz, centre) * uneven / radius;
            if (chance < swarm && r < 1.0f) {
                const float mouth = 0.12f + 0.2f * form;
                const float crater = 0.45f * mouth * (1.0f - glm::smoothstep(0.0f, mouth, r));
                const float grown = glm::smoothstep(0.0f, 0.15f, swarm - chance);
                highest = std::max(highest, grown * radius * (0.18f + 0.16f * form) * (1.0f - std::max(r, mouth) - crater));
            }
        }
        return highest;
    }

    /** Volcanoes of the volcanic zones; the small ones stand between and on the feet of the large ones. */
    inline Volcano volcano_at(const glm::vec2 xz, const uint32_t seed) {
        Volcano volcano = great_volcano(xz, seed);
        volcano.relief += cinder_cone_relief(xz, seed) * (1.0f - glm::smoothstep(150.0f, 600.0f, volcano.relief)) * (1.0f - volcano.lava);
        return volcano;
    }

    /** Dunes: winding crests across the wind, gentle on its side and steep in its lee, with small ones on their backs. */
    inline float dune_relief(const glm::vec2 xz, const uint32_t seed) {
        const float along = 0.8f * xz.x + 0.6f * xz.y, across = 0.8f * xz.y - 0.6f * xz.x;
        const float bend = 0.55f * gradient_noise(glm::vec3(xz / 1900.0f, 42.5f), seed + 181u);
        float crest = 0.0f;
        for (uint32_t i = 0; i < 2; ++i) {
            // moved downwind the more the higher it is
            const float n = gradient_noise({(along - 95.0f * crest) / 430.0f + bend, across / 1300.0f, 43.5f}, seed + 181u);
            crest = std::max(1.0f - 1.8f * std::abs(n), 0.0f);
            crest *= crest;
        }
        const float size = 0.5f + 0.5f * glm::smoothstep(-0.35f, 0.35f, gradient_noise(glm::vec3(xz / 3700.0f, 44.5f), seed + 181u));
        const float ripple = std::max(1.0f - 2.0f * std::abs(gradient_noise({along / 62.0f, across / 170.0f, 45.5f}, seed + 181u)), 0.0f);
        return 72.0f * size * crest + 4.0f * ripple * ripple;
    }

    /** Terraces: wide level steps of 22 m with short slopes between them. */
    inline float terrace_relief(const glm::vec2 xz, const uint32_t seed) {
        const float n = 3.2f + 7.0f * fbm(glm::vec3(xz / 3200.0f, 46.5f), 2, seed + 182u) + 0.16f * gradient_noise(glm::vec3(xz / 240.0f, 47.5f), seed + 182u);
        const float steps = std::max(n, 0.0f);
        return 22.0f * (std::floor(steps) + glm::smoothstep(0.70f, 1.0f, glm::fract(steps)));
    }

    /** Canyons: a high plain cut down to the old ground by winding gorges, three walls with benches between them. */
    inline float canyon_relief(const glm::vec2 xz, const uint32_t seed) {
        const float n = std::abs(fbm(glm::vec3(xz / 3600.0f, 48.5f), 3, seed + 183u) + 0.022f * gradient_noise(glm::vec3(xz / 330.0f, 49.5f), seed + 183u));
        return 230.0f * (0.36f * glm::smoothstep(0.034f, 0.045f, n) + 0.30f * glm::smoothstep(0.070f, 0.081f, n) +
                         0.34f * glm::smoothstep(0.118f, 0.131f, n));
    }

    /** Karst: groups of limestone towers, 70 - 230 m high, with walls that stand almost upright. */
    inline float karst_relief(const glm::vec2 xz, const uint32_t seed) {
        constexpr float CELL = 340.0f;
        const float crowd = glm::smoothstep(-0.25f, 0.1f, gradient_noise(glm::vec3(xz / 2300.0f, 50.5f), seed + 184u));
        const glm::vec2 lobes = {gradient_noise(glm::vec3(xz / 75.0f, 51.5f), seed + 184u), gradient_noise(glm::vec3(xz / 75.0f, 52.5f), seed + 184u)};
        const glm::vec2 place = xz + 26.0f * lobes;
        const glm::ivec2 own = glm::ivec2(glm::floor(place / CELL));
        float highest = 0.0f;
        for (int32_t i = 0; i < 9; ++i) {
            const glm::ivec2 cell = own + glm::ivec2(i % 3 - 1, i / 3 - 1);
            const uint32_t h = hash_lattice({cell.x, 15, cell.y}, seed + 184u);
            const glm::vec2 shift = glm::vec2(static_cast<float>(h & 255u), static_cast<float>((h >> 8) & 255u)) / 255.0f;
            const float size = static_cast<float>((h >> 16) & 255u) / 255.0f;
            const float r = glm::distance(place, (glm::vec2(cell) + shift) * CELL) / (52.0f + 75.0f * size);
            const bool stands = (h >> 24) < 170u;
            if (stands && r < 1.0f) highest = std::max(highest, (70.0f + 160.0f * size) * (1.0f - 0.18f * r * r) * (1.0f - glm::smoothstep(0.55f, 1.0f, r)));
        }
        return highest * crowd;
    }

    /** m, how much the relief of a zone may rise or fall between two points at this distance (m). */
    inline float largest_step(const Biome biome, const float distance) {
        switch (biome) {
            case Biome::KARST: return std::min(6.0f * distance, 230.0f);
            case Biome::CANYON: return std::min(3.0f * distance, 230.0f);
            case Biome::DUNES: return std::min(0.8f * distance, 76.0f);
            case Biome::TERRACE_STEPPE: return std::min(1.2f * distance, 44.0f);
            case Biome::VOLCANIC: return std::min(1.4f * distance, 1000.0f);
            default: return 0.0f;
        }
    }

    /** The ground with the relief of its zone, but for the volcanoes. flat: height of the land there without any hills. */
    inline float zone_relief(const glm::vec2 xz, const float height, const float flat, const float reach, const ZoneGround &ground, const uint32_t seed) {
        // not on beaches, at rivers and lakes, high in the mountains; salt fills basins only
        const float limit = ground.biome == Biome::SALT_FLAT ? 300.0f : 1000.0f;
        const float share = ground.fade * (1.0f - reach) * glm::smoothstep(4.0f, 25.0f, height) *
                            (1.0f - glm::smoothstep(limit, limit + 500.0f, height - flat));
        if (share <= 0.0f) return height;
        switch (ground.biome) {
            case Biome::DUNES: return height + share * dune_relief(xz, seed);
            case Biome::TERRACE_STEPPE: return height + share * terrace_relief(xz, seed);
            case Biome::CANYON: return height + share * canyon_relief(xz, seed);
            case Biome::KARST: return height + share * karst_relief(xz, seed);
            case Biome::SALT_FLAT: return glm::mix(height, flat, 0.985f * share);
            default: return height;
        }
    }

    // m to the neighbours that give the slope of the noise of a line: with less the rounding, which grows with the distance from
    // the origin, would move the cliffs of the shaders against these
    inline constexpr float LINE_STEP = 32.0f;

    /** canyon: two walls that face each other, 120 .. 240 m apart; else a single line. */
    inline CliffLine cliff_line(const glm::vec2 xz, const bool canyon, const uint32_t seed) {
        constexpr float SCALE = 7000.0f, E = LINE_STEP;
        const float offset = canyon ? 34.5f : 33.5f;
        const float n = fbm(glm::vec3(xz / SCALE, offset), 5, seed + 160u);
        const float nx = fbm(glm::vec3((xz + glm::vec2(E, 0.0f)) / SCALE, offset), 5, seed + 160u);
        const float nz = fbm(glm::vec3((xz + glm::vec2(0.0f, E)) / SCALE, offset), 5, seed + 160u);
        const glm::vec2 g = glm::vec2(nx - n, nz - n) / E;
        const float steepness = std::max(glm::length(g), 2e-5f);
        if (!canyon) return {n / steepness, n, g / steepness};
        const float width = 90.0f + 60.0f * gradient_noise(glm::vec3(xz / 900.0f, 35.5f), seed + 161u);
        return {std::abs(n) / steepness - width, std::abs(n), g / (n < 0.0f ? -steepness : steepness)};
    }

    // m between the middles of two provinces of the rock walls
    inline constexpr float WALL_PROVINCE = 42000.0f;

    /** Where the rock walls stand and which way: every province has a direction of its own. */
    struct WallPlace {
        // > 0.1: walls of a kilometre stand here and there, and no other cliffs do; 0 between two provinces
        float region = 0.0f;

        // of the province: 32 random bits
        uint32_t dice = 0;
    };

    inline WallPlace wall_place(const glm::vec2 xz, const uint32_t seed) {
        WallPlace place = {.region = gradient_noise(glm::vec3(xz / 45000.0f, 38.5f), seed + 173u)};
        if (place.region <= 0.0f) return place;

        // the nearest middle and the next one
        const glm::ivec2 cell = glm::ivec2(glm::floor(xz / WALL_PROVINCE));
        float nearest = 1e9f, next = 1e9f;
        for (int32_t k = 0; k < 9; ++k) {
            const glm::ivec2 c = cell + glm::ivec2(k % 3 - 1, k / 3 - 1);
            const uint32_t h = hash_lattice({c.x, 18, c.y}, seed + 185u);
            const glm::vec2 middle = (glm::vec2(c) + 0.2f + 0.6f * glm::vec2(static_cast<float>(h & 255u), static_cast<float>((h >> 8) & 255u)) / 255.0f) * WALL_PROVINCE;
            const float away = glm::distance(xz, middle);
            next = std::min(next, std::max(nearest, away));
            if (away < nearest) {
                nearest = away;
                place.dice = h;
            }
        }
        place.region *= glm::smoothstep(0.0f, 5000.0f, next - nearest);
        return place;
    }

    // m between two rock walls
    inline constexpr float WALL_SPACING = 17000.0f;

    /**
     * Grows by about 1 per WALL_SPACING in the direction turn, bent but never turning back: its whole numbers are lines that
     * cannot close, so that no wall runs around a tower.
     */
    inline float wall_course(const glm::vec2 xz, const glm::vec2 turn, const uint32_t seed) {
        const float ahead = glm::dot(xz, turn);
        return (ahead + 40000.0f * gradient_noise(glm::vec3(xz / 130000.0f, 39.5f), seed + 174u)) / WALL_SPACING +
               0.30f * gradient_noise(glm::vec3(xz / 14000.0f, 46.5f), seed + 174u) + 0.055f * gradient_noise(glm::vec3(xz / 3600.0f, 47.5f), seed + 174u) +
               0.015f * gradient_noise(glm::vec3(xz / 1100.0f, 48.5f), seed + 174u);
    }

    /** The nearest line of the walls: noise is the distance in WALL_SPACING, block: number of the raised land behind it. Some blocks rise
     * on the one side, some on the other. */
    inline CliffLine wall_line(const glm::vec2 xz, const uint32_t dice, const uint32_t seed, int32_t &block) {
        constexpr float E = LINE_STEP;
        const float angle = 6.2831853f * static_cast<float>((dice >> 16) & 255u) / 256.0f;
        const glm::vec2 turn = {std::cos(angle), std::sin(angle)};
        const float n = wall_course(xz, turn, seed);
        const glm::vec2 g = glm::vec2(wall_course(xz + glm::vec2(E, 0.0f), turn, seed) - n, wall_course(xz + glm::vec2(0.0f, E), turn, seed) - n) / E;
        const float steepness = std::max(glm::length(g), 0.25f / WALL_SPACING);
        block = static_cast<int32_t>(std::floor(n + 0.5f));
        const float side = (hash_lattice({block, 20, 3}, seed + dice) & 1u) == 0u ? 1.0f : -1.0f;
        const float beyond = side * (n - static_cast<float>(block));
        return {beyond / steepness, beyond, side * g / steepness};
    }

    /**
     * Rock walls of 0.5 .. 1.4 km: tilted blocks of land, steep on one side, falling back to the plain over 7 km. A wall has
     * WALL_STEPS steps with ledges between them. The steps stand farther apart than two CLIFF_REACH, so a point has to do with
     * the nearest one only, which is a cliff like any other. low: height without the wall, plain: continent_level.
     */
    inline Cliff rock_wall(const glm::vec2 xz, const float low, const float plain, const WallPlace &place, const uint32_t seed) {
        Cliff cliff = {.low = low};

        // nothing steep but the wall: every share changes over kilometres
        float share = glm::smoothstep(0.10f, 0.22f, place.region) * glm::smoothstep(100.0f, 200.0f, plain) * (1.0f - glm::smoothstep(9000.0f, 12000.0f, low));
        if (share <= 0.0f) return cliff;
        glm::vec2 lake;
        float radius;
        if (lake_in_cell(glm::ivec2(glm::floor(xz / LAKE_CELL)), seed, lake, radius)) {
            share *= glm::smoothstep(1.6f * radius, 1.6f * radius + 2000.0f, glm::distance(xz, lake));
        }
        if (share <= 0.0f) return cliff;
        int32_t block;
        cliff.line = wall_line(xz, place.dice, seed, block);

        // some blocks lie flat
        const uint32_t h = hash_lattice({block, 19, 3}, seed + place.dice);
        if ((h & 255u) < 90u) return cliff;
        const float height = (950.0f + 600.0f * gradient_noise(glm::vec3(xz / 7000.0f, 40.5f), seed + 175u)) * share *
                             (1.0f - glm::smoothstep(0.05f, 0.48f, cliff.line.noise));
        if (height <= 0.0f) return cliff;
        cliff.wall = height;

        // buttresses, corners and gullies
        float distance = cliff.line.distance;
        if (std::abs(distance) < 1500.0f) {
            distance += (90.0f * gradient_noise(glm::vec3(xz / 330.0f, 41.5f), seed + 176u) + 30.0f * gradient_noise(glm::vec3(xz / 95.0f, 42.5f), seed + 177u)) *
                        (1.0f - glm::smoothstep(700.0f, 1500.0f, std::abs(distance)));
        }

        // scree piled up against the wall, in cones
        const float cones = 0.75f + 0.5f * gradient_noise(glm::vec3(xz / 210.0f, 43.5f), seed + 178u);
        const float scree = glm::smoothstep(-0.36f * height, 10.0f, distance);
        cliff.low += 0.11f * height * cones * scree * scree;

        // the nearest step: the ledges climb and fall along the wall, run into each other, the scree or the top, and end there
        const float split = gradient_noise(glm::vec3(xz / 1700.0f, 44.5f), seed + 179u), ledge = gradient_noise(glm::vec3(xz / 1300.0f, 45.5f), seed + 180u);
        const float lowest = glm::clamp(0.40f + 1.5f * split, 0.0f, 1.0f), middle = (1.0f - lowest) * glm::clamp(0.5f + 1.6f * ledge, 0.0f, 1.0f);
        const glm::vec3 rises = {lowest, middle, 1.0f - lowest - middle};
        const glm::vec3 starts = {0.0f, 78.0f + 34.0f * ledge, 160.0f + 34.0f * ledge + 34.0f * split};
        int32_t step = 0;
        for (int32_t k = 1; k < WALL_STEPS; ++k) {
            if (distance > 0.5f * (starts[k - 1] + starts[k])) {
                step = k;
                cliff.low += rises[k - 1] * height;
            }
        }
        cliff.rise = rises[step] * height;
        cliff.line.distance = distance - starts[step];
        return cliff;
    }

    /**
     * Cliffs along coasts, canyons in dry parts of the inland, walls in the mountains. low: height without them, region:
     * WallPlace::region.
     */
    inline Cliff cliff_at(const glm::vec2 xz, const float low, const float mountain, const float waterWeight, const float region, const uint32_t seed) {
        Cliff cliff = {.low = low};

        // no cliff between the two bands: they use different lines
        const float coast = glm::smoothstep(-30.0f, -12.0f, low) * (1.0f - glm::smoothstep(45.0f, 90.0f, low));
        const float inland = glm::smoothstep(110.0f, 180.0f, low) * (1.0f - glm::smoothstep(0.02f, 0.10f, region));
        if (coast + inland <= 0.0f || waterWeight >= 1.0f) return cliff;
        const float crowd = gradient_noise(glm::vec3(xz / 11000.0f, 36.5f), seed + 162u);
        const float share = coast * glm::smoothstep(-0.15f, 0.05f, crowd) +
                            inland * glm::smoothstep(0.12f, 0.24f, crowd + 0.25f * glm::smoothstep(0.3f, 0.6f, mountain));
        if (share <= 0.0f) return cliff;
        cliff.canyon = inland > 0.0f;
        cliff.line = cliff_line(xz, cliff.canyon, seed);
        const float height = 85.0f + 75.0f * gradient_noise(glm::vec3(xz / 2600.0f, 37.5f), seed + 163u);

        // the raised land falls back to the plain gently
        cliff.rise = height * share * (1.0f - waterWeight) * (1.0f - glm::smoothstep(0.08f, 0.45f, cliff.line.noise));
        return cliff;
    }

    /** The height at a cliff whose low is the ground at its foot. */
    inline float cliff_height(const Cliff &cliff) { return cliff.low + cliff.rise * glm::smoothstep(-4.0f, 4.0f, cliff.line.distance); }

    /** 0 .. 1: shallow sea around the continents, then the slope down to the deep sea floor. */
    inline float shelf_share(const Continent &at) { return glm::smoothstep(-0.1f, 0.2f, -at.ocean); }

    /** 0 .. 1, how much of the ground is the deep sea floor, which drowns the land there. */
    inline float drowned_share(const Continent &at) { return shelf_share(at) * at.deep; }

    /** m, the sea floor that drowns the land. deep: drowned_share. */
    inline float drowned_floor(const glm::vec2 xz, const float deep, const uint32_t seed) { return ocean_floor(xz, glm::smoothstep(0.6f, 1.0f, deep), seed); }

    /** A crater with a lake or lava. */
    struct Crater {
        // Volcano::share, > CRATER_REACH: none near
        float share = 1e9f;

        // of the rim, m
        float radius = 1.0f;

        // m, of the water or the lava
        float level = 0.0f;
        bool lava = false;
    };

    /** m, the water or the lava in the crater; far below the ground where the land around the volcano cannot hold it. */
    inline float crater_level(const Volcano &volcano, const uint32_t seed) {
        const Continent at = continent(volcano.centre, seed);
        const ZoneGround ground = zone_ground(volcano.centre, seed);
        float mountain, level;
        const float land = raw_land(volcano.centre, at, seed, &mountain, &level);
        const float share = ground.biome == Biome::VOLCANIC ? ground.fade * glm::smoothstep(4.0f, 25.0f, land) : 0.0f;

        // lava stands higher than a lake: it runs over
        const float below = (volcano.kind == CRATER_LAVA ? 0.35f : 0.6f) * share * volcano.depth;
        const float filled = glm::mix(land + at.plateau + share * volcano.rim, -220.0f, shelf_share(at)) - below;
        return share > 0.5f && filled > 16.0f ? filled : -1e9f;
    }

    /** The ground in and around a crater: a level floor or the bed of the lake, walls, and a rim that is nowhere too low. */
    inline float crater_ground(const Crater &crater, const float height) {
        const float s = crater.share;
        if (s >= CRATER_REACH) return height;
        if (s < CRATER_POND) {
            const float deep = s / CRATER_POND;
            return crater.level - (crater.lava ? 0.0f : (2.0f + 0.12f * crater.radius) * (1.0f - deep * deep));
        }
        const float beach = crater.level + 0.25f * (s - CRATER_POND) * crater.radius;
        const float dam = crater.level + 6.0f - 0.6f * std::max(s - 1.0f, 0.0f) * crater.radius - 1000.0f * glm::smoothstep(1.4f, CRATER_REACH, s);
        return std::max(glm::mix(std::min(beach, height), height, glm::smoothstep(CRATER_POND, 1.0f, s)), std::min(beach, dam));
    }

    /** The ground with the notch that a stream of lava has cut into the rim. channel: Volcano::channel. */
    inline float crater_channel(const Crater &crater, const float channel, const float height) {
        const float cut = channel * (1.0f - glm::smoothstep(2.5f, 4.0f, crater.share));
        const float bed = crater.level - CHANNEL_FALL * std::max(crater.share - CRATER_POND, 0.0f) * crater.radius;
        return std::min(height, glm::mix(height, bed, cut));
    }

    /** The land before the water runs over it. */
    struct DryLand {
        float height = 0.0f;

        // continent_level
        float level = 0.0f;

        // WallPlace::region
        float region = 0.0f;
        float mountain = 0.0f;
        ZoneGround ground = {};

        // the rock wall, which the height has already
        Cliff wall = {};
        Crater crater = {};

        // Volcano::lava, ::cooled, ::heat
        float lava = 0.0f;
        float cooled = 0.0f;
        float heat = 0.0f;
    };

    /** With the rock walls, the volcanoes and the slope into the sea (shelf_share), without the other cliffs and the relief of the zones. */
    inline DryLand dry_land(const glm::vec2 xz, const Continent &at, const uint32_t seed) {
        DryLand land;
        float height = raw_land(xz, at, seed, &land.mountain, &land.level);
        float channel = 0.0f;
        if (height > -31.0f) {
            land.ground = zone_ground(xz, seed);
            if (land.ground.biome == Biome::VOLCANIC && land.ground.fade > 0.0f) {
                const float share = land.ground.fade * glm::smoothstep(4.0f, 25.0f, height);
                const Volcano volcano = volcano_at(xz, seed);
                height += share * volcano.relief;
                if (volcano.kind != CRATER_DRY && (volcano.share < CRATER_REACH || std::max(volcano.channel, volcano.heat) > 0.0f)) {
                    const float level = crater_level(volcano, seed);
                    if (level > 0.0f) {
                        land.crater = {.share = volcano.share, .radius = volcano.radius, .level = level, .lava = volcano.kind == CRATER_LAVA};
                        land.lava = volcano.lava * glm::smoothstep(0.4f, 0.6f, land.ground.fade);
                        land.cooled = volcano.cooled;
                        land.heat = volcano.heat * glm::smoothstep(0.4f, 0.6f, land.ground.fade);
                        channel = volcano.channel;
                    }
                    else height -= share * volcano.depth * (1.0f - glm::smoothstep(0.35f, 1.0f, volcano.share));
                }
            }
        }
        height += at.plateau;
        const WallPlace place = wall_place(xz, seed);
        land.region = place.region;
        land.wall = rock_wall(xz, height, land.level, place, seed);
        land.wall.rise *= glm::smoothstep(1.2f, CRATER_REACH, land.crater.share);
        land.height = crater_ground(land.crater, glm::mix(cliff_height(land.wall), -220.0f, shelf_share(at)));
        if (channel > 0.0f) land.height = crater_channel(land.crater, channel, land.height);
        return land;
    }

    /** Water or lava in the crater and the lava on the flanks; no river runs into a crater. fall: the waterfall of carve_water. */
    inline void fill_crater(const DryLand &land, float &height, InlandWater &water, Cliff &fall) {
        const float s = land.crater.share;
        float lava = land.lava * (1.0f - water.weight);

        // the rivers quench it
        const float cooled = std::max(land.cooled, glm::smoothstep(0.2f, 0.8f, water.reach));
        if (s < CRATER_REACH) {
            height = glm::mix(land.height, height, glm::smoothstep(1.4f, CRATER_REACH, s));
            water = {};
            water.reach = 1.0f - glm::smoothstep(1.4f, CRATER_REACH, s);
            fall = {};
            if (land.crater.lava) {
                lava = std::max(lava, 1.0f - glm::smoothstep(CRATER_POND, CRATER_POND + 0.05f, s));
                water.heat = 1.0f - glm::smoothstep(0.8f, 1.6f, s);
            } else if (s < 0.85f) {
                water.kind = InlandWater::CRATER;
                water.level = land.crater.level;
                water.weight = 1.0f - glm::smoothstep(0.72f, 0.85f, s);
            }
        }
        water.heat = std::max(water.heat, land.heat);
        if (lava > 0.0f) {
            water.kind = InlandWater::LAVA;
            water.level = height;
            water.weight = lava;
            water.flow = {s < 1.0f ? land.cooled : cooled, 0.0f};
        }
    }

    /** Lava lies on the finished ground, and the sea quenches it. */
    inline void settle_lava(InlandWater &water, const float height) {
        if (water.kind != InlandWater::LAVA) return;
        water.level = height;
        water.flow.x = std::max(water.flow.x, 1.0f - glm::smoothstep(2.0f, 14.0f, height));
    }

    /**
     * Height of the terrain without its 3D noise. cliff: for the wall, which the height only has as a steep ramp. wet: with
     * rivers and lakes.
     */
    inline float base_height_water(const glm::vec2 xz, const uint32_t seed, float *mountain, InlandWater &water, Cliff &cliff, ZoneGround &ground, const bool wet = true) {
        const Continent at = continent(xz, seed);
        const DryLand land = dry_land(xz, at, seed);
        *mountain = land.mountain;
        ground = land.ground;
        water = {};
        cliff = {};

        const float shelf = shelf_share(at);
        const float deep = drowned_share(at);
        const float floor = deep > 0.0f ? drowned_floor(xz, deep, seed) : 0.0f;
        float height = land.height;
        if (wet) {
            // the water lies on the real ground, so no river runs on over the sea; the sea takes the same share of the cut below
            const float real = glm::mix(height, floor, deep);
            height += (carve_water(xz, real, seed, water, cliff) - real) / std::max(1.0f - deep, 0.5f);
        }
        fill_crater(land, height, water, cliff);
        if (ground.fade > 0.0f) {
            height = zone_relief(xz, height, glm::mix(steepen_shore(land.level + plateau_swell(xz, at.plateau, seed)) + at.plateau, -220.0f, shelf), water.reach, ground, seed);
        }
        if (shelf > 0.0f) {
            *mountain *= 1.0f - shelf;
            height = glm::mix(height, floor, deep);
        }
        if (cliff.rise > 0.0f || (land.wall.wall > 0.0f && shelf <= 0.0f)) {
            // a waterfall or a rock wall: the height has the step already
            if (cliff.rise <= 0.0f) cliff = land.wall;
            cliff.low = 0.0f;
            cliff.low = height - cliff_height(cliff);
            settle_lava(water, height);
            return height;
        }

        // lava digs no valley, it falls down the cliffs
        const bool dry = water.kind == InlandWater::NONE || water.kind == InlandWater::LAVA;
        cliff = cliff_at(xz, height, *mountain, std::max(water.reach, dry ? 0.0f : water.weight), land.region, seed);

        // no rock stands in the sand and the salt
        cliff.rise *= 1.0f - ground.calm;
        height = cliff_height(cliff);
        settle_lava(water, height);
        return height;
    }

    inline float base_height_water(const glm::vec2 xz, const uint32_t seed, float *mountain, InlandWater &water) {
        Cliff cliff;
        ZoneGround ground;
        return base_height_water(xz, seed, mountain, water, cliff, ground);
    }

    /**
     * How far (m) the wall stands out at p: hard beds and lumps lean over the softer rock between them, the foot is
     * undercut.
     */
    inline float cliff_bulge(const Cliff &cliff, const glm::vec3 p, const uint32_t seed) {
        if (cliff.wall > 0.0f) {
            // slabs and pillars far taller than wide that meet in sharp corners; the lattice leans, or its rows would show
            const glm::vec3 q = {p.x + 0.23f * p.y, p.y + 0.31f * p.x - 0.27f * p.z, p.z - 0.19f * p.y};
            const float corners = std::abs(gradient_noise(glm::vec3(q.x / 88.0f, q.y / 390.0f, q.z / 88.0f), seed + 164u));
            const float pillars = std::abs(gradient_noise(glm::vec3(q.x / 31.0f, q.y / 150.0f, q.z / 31.0f), seed + 164u));

            // roofs: here and there the wall leans out more and more upwards and then steps back
            const float place = gradient_noise(q / 230.0f, seed + 165u);
            const float lean = glm::fract(q.y / 130.0f + 2.2f * place);
            const float roofs = 17.0f * glm::smoothstep(-0.05f, 0.2f, place) * (lean - glm::smoothstep(0.9f, 1.0f, lean));
            const float bulge = 13.0f - 52.0f * corners - 17.0f * pillars + roofs;
            return glm::clamp(bulge, 4.0f - CLIFF_REACH, CLIFF_REACH - 4.0f) * glm::smoothstep(8.0f, 45.0f, cliff.rise);
        }
        const float lumps = 17.0f * gradient_noise(glm::vec3(p.x / 55.0f, p.y / 24.0f, p.z / 55.0f), seed + 164u);
        const float bed = glm::fract(p.y / 17.0f + 0.9f * gradient_noise(p / 90.0f, seed + 165u));
        const float ledges = 5.0f * (glm::smoothstep(0.1f, 0.35f, bed) - glm::smoothstep(0.75f, 1.0f, bed) - 0.55f);
        const float foot = (p.y - cliff.low - 4.0f) / 6.0f;
        const float bulge = (lumps + ledges - 6.0f * std::exp(-foot * foot)) * glm::smoothstep(8.0f, 45.0f, cliff.rise);

        // behind the falling water
        return cliff.fall ? glm::clamp(bulge, -6.0f, -1.0f) : bulge;
    }

    inline constexpr float MOUTH_CELL = 1100.0f;

    // m from the wall to the hall at the end, and how much lower its floor lies
    inline constexpr float MOUTH_LENGTH = 150.0f;
    inline constexpr float MOUTH_DROP = 46.0f;

    /** Cave entrance at the foot of a cliff, seen from a column. */
    struct CaveMouth {
        // m from the entrance into the rock and across, on the winding way; along is far below 0 without an entrance
        float along = -1e9f;
        float across = 0.0f;

        // 0 .. 1, closes the ones below low cliffs and at the sea
        float open = 0.0f;
    };

    /** Entrance of a cell of MOUTH_CELL: a point on the line of the cliffs near a random point; false without one within 450 m. */
    inline bool mouth_in_cell(const glm::ivec2 cell, const bool canyon, const uint32_t seed, glm::vec2 &entrance, glm::vec2 &inward) {
        const uint32_t h = hash_lattice({cell.x, 17, cell.y}, seed + 166u);
        const glm::vec2 start = (glm::vec2(cell) + 0.2f + 0.6f * glm::vec2(static_cast<float>(h & 255u), static_cast<float>((h >> 8) & 255u)) / 255.0f) *
                                MOUTH_CELL;
        entrance = start;
        float left = 1e9f;
        for (uint32_t i = 0; i < 5; ++i) {
            const CliffLine line = cliff_line(entrance, canyon, seed);
            left = line.distance;
            inward = line.inward;

            // no cliff near this cell
            if (i == 0 && std::abs(left) > 700.0f) return false;
            entrance -= inward * glm::clamp(left, -250.0f, 250.0f);
        }
        return std::abs(left) < 0.5f && glm::distance(entrance, start) < 450.0f;
    }

    inline CaveMouth cave_mouth(const glm::vec2 xz, const Cliff &cliff, const uint32_t seed) {
        CaveMouth mouth;
        if (cliff.fall || cliff.wall > 0.0f || cliff.rise < 12.0f || cliff.low < 1.0f || cliff.line.distance < -40.0f || cliff.line.distance > 280.0f) return mouth;
        const glm::ivec2 cell = glm::ivec2(glm::floor(xz / MOUTH_CELL));
        float nearest = 300.0f;
        for (int32_t k = 0; k < 9; ++k) {
            glm::vec2 entrance, inward;
            const glm::ivec2 other = cell + glm::ivec2(k % 3 - 1, k / 3 - 1);

            // the start lies in the middle 60 % of its cell
            const glm::vec2 lo = (glm::vec2(other) + 0.2f) * MOUTH_CELL - 750.0f, hi = (glm::vec2(other) + 0.8f) * MOUTH_CELL + 750.0f;
            const bool near = xz.x > lo.x && xz.y > lo.y && xz.x < hi.x && xz.y < hi.y;
            if (near && mouth_in_cell(other, cliff.canyon, seed, entrance, inward)) {
                const glm::vec2 q = xz - entrance;
                const float along = glm::dot(q, inward);
                const float distance = glm::length(q - inward * glm::clamp(along, 0.0f, MOUTH_LENGTH));
                if (distance < nearest) {
                    nearest = distance;
                    mouth.along = along;
                    mouth.across = glm::dot(q, glm::vec2(-inward.y, inward.x));
                }
            }
        }
        mouth.across += 22.0f * gradient_noise(glm::vec3(mouth.along / 70.0f, 0.5f, 0.5f), seed + 167u) *
                        glm::smoothstep(5.0f, 60.0f, mouth.along);
        mouth.open = glm::smoothstep(12.0f, 32.0f, cliff.rise) * glm::smoothstep(1.0f, 3.0f, cliff.low);
        return mouth;
    }

    /** The way in: open below 0. A wide mouth, a winding passage down with a level floor, a hall where the caves begin. */
    inline float mouth_density(const CaveMouth &mouth, const Cliff &cliff, const glm::vec3 p, const uint32_t seed) {
        if (mouth.open <= 0.0f || mouth.along < -30.0f || mouth.along > MOUTH_LENGTH + 40.0f || std::abs(mouth.across) > 50.0f) return 1000.0f;
        const float down = glm::clamp((mouth.along - 12.0f) / (MOUTH_LENGTH - 12.0f), 0.0f, 1.0f);
        const float hall = glm::smoothstep(MOUTH_LENGTH - 45.0f, MOUTH_LENGTH, mouth.along);
        const float radius = (glm::mix(9.5f, 5.5f, glm::smoothstep(0.0f, 55.0f, mouth.along)) + 9.0f * hall) * mouth.open;
        const float floor = cliff.low + 0.5f - MOUTH_DROP * down;
        const float beyond = std::max(mouth.along - MOUTH_LENGTH, std::max(-16.0f - mouth.along, 0.0f));

        // the walls hardly bulge in: the way stays open
        const float rough = std::min(3.2f * gradient_noise(p / 11.0f, seed + 168u) + 5.0f * gradient_noise(p / 30.0f, seed + 169u), 1.2f);
        const float round = glm::length(glm::vec3(mouth.across, (p.y - floor - radius * 0.45f) * 1.15f, beyond)) - radius + rough;
        return std::max(round, floor + 0.12f * rough - p.y) * 0.45f;
    }

    /** Without the rivers and lakes: for a search far away, where the net is not there yet and would take long. */
    inline float base_height_dry(const glm::vec2 xz, const uint32_t seed, float *mountain) {
        InlandWater water;
        Cliff cliff;
        ZoneGround ground;
        return base_height_water(xz, seed, mountain, water, cliff, ground, false);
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

    /** Mirrors pitsForVoxel in density.glsl: LOD 2 reaches farther than the deepest pit. */
    inline bool pits_for_voxel(const float voxel) { return voxel < 16.0f; }

    inline float mantle_ceiling(const glm::vec2 xz, const uint32_t seed) {
        const float broad = fbm(glm::vec3(xz / 1800.0f, 3.5f), 3, seed + 30u) * 110.0f;
        float ridge = 1.0f - std::abs(gradient_noise(glm::vec3(xz / 140.0f, 4.5f), seed + 31u));
        ridge *= ridge;
        ridge *= ridge * ridge;
        return Constants::MANTLE_CEILING + broad - ridge * 170.0f;
    }

    /** 0 .. 1, how wide the pits are open: closed under rivers and lakes, whose water would hang over them. reach: InlandWater. */
    inline float pit_opening(const float reach) { return 1.0f - glm::smoothstep(0.7f, 0.95f, reach); }

    /** h: height of the column, reach: of its InlandWater. */
    inline float pit_density(const glm::vec3 p, const float h, const float reach, const uint32_t seed) {
        Doline dl;
        if (!doline_at({p.x, p.z}, seed, dl) || dl.pitDepth <= 0.0f) {
            return 1000.0f;
        }
        const glm::vec2 xz = {p.x, p.z};
        const float mask = karst_mask(xz, h + dl.depth, seed) * pit_opening(reach);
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

    /**
     * Squeezes: straight joints in the rock, 0.5 to 0.9 m wide, 4 to 8 m high and up to 70 m long, that a person just fits
     * through. The grid of the mesh is wider than they are. They survive because the middle of each lies on lattice points of
     * every level that has caves (even metres, along an axis or a diagonal): these are open, their neighbours are rock, and
     * the walls between them come out exactly as wide as here.
     */
    inline float squeeze_density(const glm::vec3 p, const uint32_t seed) {
        constexpr glm::vec3 CELL = {96.0f, 40.0f, 96.0f};
        float d = 1000.0f;
        for (uint32_t layer = 0; layer < 2; ++layer) {
            const glm::vec3 shift = static_cast<float>(layer) * 0.5f * CELL;
            const glm::ivec3 cell = glm::ivec3(glm::floor((p + shift) / CELL));
            const uint32_t h = hash_lattice(cell, seed + 190u + static_cast<uint32_t>(layer));
            const glm::ivec3 aside = glm::ivec3((h >> 4) % 13u, (h >> 8) % 15u, (h >> 12) % 13u) - glm::ivec3(6, 7, 6);
            const glm::vec3 q = p - ((glm::vec3(cell) + 0.5f) * CELL - shift + 2.0f * glm::vec3(aside));
            const uint32_t course = (h >> 2) & 3u;
            const float turned = course == 2u ? q.z : -q.z;
            const glm::vec2 way = course == 0u ? glm::vec2(q.x, q.z) : course == 1u ? glm::vec2(q.z, q.x)
                                                                                      : glm::vec2(q.x + turned, q.x - turned) * 0.70710678f;
            const float reach = 22.0f + 14.0f * static_cast<float>((h >> 16) & 255u) / 255.0f;
            const float rise = 2.2f + 1.8f * static_cast<float>(h >> 24) / 255.0f;
            if ((h & 3u) != 0u && std::abs(way.y) < reach + 4.0f && std::abs(q.y) < rise + 4.0f) {
                // closing toward its ends and to a crack at the top
                const float halfWidth = 0.35f + 0.2f * gradient_noise(p / 4.0f, seed + 192u) - 0.08f * std::max(std::abs(way.y) - reach + 4.0f, 0.0f) -
                                        0.2f * std::max(q.y - rise + 1.5f, 0.0f);
                d = std::min(d, std::max((std::abs(way.x) - halfWidth) * 0.5f, (-rise - q.y) * 0.5f));
            }
        }
        return d;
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

    /**
     * Abandoned mines: level drifts one above the other, cross cuts between them, and inclines that climb through all levels
     * up to the open. At most one mine in each cell of 1.5 km, each with its own direction, size and layout.
     */
    struct Mine {
        // m along the drifts and across them, from the middle
        float along = 0;
        float across = 0;
        float radius = 0;

        // 0 .. 1, 0: no mine here
        float share = 0;
        uint32_t dice = 0;
    };

    inline constexpr float MINE_CELL = 1536.0f;

    // m between the levels, between the cross cuts, and of a passage: half its width, its height
    inline constexpr float MINE_LEVEL = 20.0f, MINE_CROSS = 64.0f, MINE_HALF = 1.7f, MINE_RISE = 2.9f;

    // m below the ground, where the mines end
    inline constexpr float MINE_DEPTH = 240.0f;

    // an incline climbs by one level from cross cut to cross cut; m between the inclines above one another
    inline constexpr float MINE_GRADE = MINE_LEVEL / MINE_CROSS, MINE_INCLINES = 4.0f * MINE_LEVEL;

    /** The mine of one cell. */
    struct MineSite {
        glm::vec2 centre;

        // along the drifts, of length 1
        glm::vec2 way;
        float radius;
        uint32_t dice;

        [[nodiscard]] glm::vec2 at(const float along, const float across) const { return centre + along * way + across * glm::vec2(-way.y, way.x); }
    };

    inline std::optional<MineSite> mine_in_cell(const glm::ivec2 cell, const uint32_t seed) {
        const uint32_t h = hash_lattice(glm::ivec3(cell.x, 9, cell.y), seed + 215u);
        if ((h & 7u) >= 3u) return std::nullopt;
        const uint32_t t = h * 0x9E3779B9u;
        return MineSite{.centre = (glm::vec2(cell) + 0.5f) * MINE_CELL + 600.0f * (glm::vec2(t & 1023u, (t >> 10) & 1023u) / 1023.0f - 0.5f),
                        .way = glm::normalize(glm::vec2((h >> 3) & 31u, (h >> 8) & 31u) - 15.5f),
                        .radius = 240.0f + 140.0f * static_cast<float>((t >> 20) & 255u) / 255.0f,
                        .dice = t};
    }

    inline Mine mine_at(const glm::vec2 xz, const uint32_t seed) {
        Mine mine;
        const std::optional<MineSite> site = mine_in_cell(glm::ivec2(glm::floor(xz / MINE_CELL)), seed);
        if (!site) return mine;
        const glm::vec2 q = xz - site->centre, way = site->way;
        mine.radius = site->radius;
        const float away = glm::length(q);
        if (away > mine.radius) return mine;
        mine.along = glm::dot(q, way);
        mine.across = glm::dot(q, glm::vec2(-way.y, way.x));
        mine.share = 1.0f - glm::smoothstep(mine.radius - 50.0f, mine.radius, away);
        mine.dice = site->dice;
        return mine;
    }

    // m between the drifts of a mine, and the height of its level 0
    inline float mine_spacing(const uint32_t dice) { return 44.0f + 8.0f * static_cast<float>((dice >> 5) & 3u); }
    inline float mine_base(const uint32_t dice) { return 2.0f * static_cast<float>((dice >> 7) % 10u); }

    /** Whether a piece of a drift (from cross cut i to the next one) or of a cross cut (from drift j to the next one) was dug. */
    inline bool mine_dug(const Mine &mine, const int32_t i, const int32_t j, const int32_t level, const bool cross) {
        const glm::vec2 middle = (glm::vec2(i, j) + (cross ? glm::vec2(0.0f, 0.5f) : glm::vec2(0.5f, 0.0f))) * glm::vec2(MINE_CROSS, mine_spacing(mine.dice));
        if (glm::dot(middle, middle) > (mine.radius - 45.0f) * (mine.radius - 45.0f)) return false;

        // where an incline meets the level there is always a way on
        if (cross && j == 0 && ((level - i) & 3) == 0) return true;
        return (hash_lattice(glm::ivec3(i, j, 2 * level + (cross ? 1 : 0)), mine.dice) >> 8) % 100u < (cross ? 45u : 80u);
    }

    /** Drifts are not quite straight: m aside at a place along them. */
    inline float mine_sway(const float along, const int32_t j, const int32_t level) {
        const float w = std::abs(2.0f * glm::fract(along / 90.0f + 0.37f * static_cast<float>(j) + 0.21f * static_cast<float>(level)) - 1.0f);
        return 1.8f * w * w * (3.0f - 2.0f * w) - 0.9f;
    }

    /** Cross-section of a passage, flat floor and cut corners at the top: open below 0. aside, above: m from the middle of its floor */
    inline float mine_section(const float aside, const float above) {
        return 0.5f * std::max(std::max(std::abs(aside) - MINE_HALF, std::abs(aside) + above - (MINE_HALF + MINE_RISE - 0.9f)), std::max(above - MINE_RISE, -above));
    }

    /** m to the next dug piece along a passage of which this one was not dug; at: m along it, from the start of the piece */
    inline float mine_end(const bool before, const bool after, const float at, const float piece) {
        return std::min(before ? at : 1000.0f, after ? piece - at : 1000.0f);
    }

    /** closed: > 0 keeps the inclines from opening into water or a cliff. */
    inline float mine_density(const Mine &mine, const float y, const float depth, const float closed) {
        // m around a passage where its density counts
        constexpr float REACH = 3.0f;
        if (mine.share <= 0.0f || depth > MINE_DEPTH + 10.0f) return 1000.0f;
        const float spacing = mine_spacing(mine.dice), base = mine_base(mine.dice);
        float d = 1000.0f;
        const int32_t level = static_cast<int32_t>(std::floor((y - base - 1.5f) / MINE_LEVEL + 0.5f));
        float above = y - base - MINE_LEVEL * static_cast<float>(level);
        if (above > -REACH && above < MINE_RISE + REACH) {
            int32_t j = static_cast<int32_t>(std::floor(mine.across / spacing + 0.5f));
            float aside = mine.across - static_cast<float>(j) * spacing - mine_sway(mine.along, j, level);
            if (std::abs(aside) < MINE_HALF + REACH) {
                const int32_t i = static_cast<int32_t>(std::floor(mine.along / MINE_CROSS));
                const float end = mine_dug(mine, i, j, level, false) ? 0.0f
                          : mine_end(mine_dug(mine, i - 1, j, level, false), mine_dug(mine, i + 1, j, level, false),
                                      mine.along - static_cast<float>(i) * MINE_CROSS, MINE_CROSS);
                d = std::min(d, std::max(mine_section(aside, above), 0.5f * (end - MINE_HALF)));
            }
            const int32_t i = static_cast<int32_t>(std::floor(mine.along / MINE_CROSS + 0.5f));
            aside = mine.along - static_cast<float>(i) * MINE_CROSS;
            if (std::abs(aside) < MINE_HALF + REACH) {
                j = static_cast<int32_t>(std::floor(mine.across / spacing));
                const float end = mine_dug(mine, i, j, level, true) ? 0.0f
                          : mine_end(mine_dug(mine, i, j - 1, level, true), mine_dug(mine, i, j + 1, level, true),
                                      mine.across - static_cast<float>(j) * spacing, spacing);
                d = std::min(d, std::max(mine_section(aside, above), 0.5f * (end - MINE_HALF)));
            }

            // below the ground: only the inclines reach the open
            d += std::max(0.0f, 9.0f - depth) * 0.45f;
        }
        const float aside = mine.across - 0.5f * spacing;
        if (std::abs(aside) < MINE_HALF + REACH) {
            above = y - base - MINE_GRADE * mine.along;
            above -= MINE_INCLINES * std::floor((above - 1.5f) / MINE_INCLINES + 0.5f);
            const float end = 0.5f * (glm::length(glm::vec2(mine.along, mine.across)) - mine.radius + 20.0f);
            d = std::min(d, std::max(mine_section(aside, above), end) + closed * std::max(0.0f, 9.0f - depth) * 0.45f);
        }
        return d + 0.5f * std::max(0.0f, depth - MINE_DEPTH);
    }

    /** swamp_standing at a point, base: base height there. */
    inline float swamp_standing_at(const glm::vec2 xz, const float base, const uint32_t seed) {
        float mountain;
        const float east = base_height(xz + glm::vec2(SWAMP_SPAN, 0.0f), seed, &mountain) - base;
        const float south = base_height(xz + glm::vec2(0.0f, SWAMP_SPAN), seed, &mountain) - base;
        return swamp_standing(glm::length(glm::vec2(east, south)) / SWAMP_SPAN);
    }

    /** Everything the density needs that depends on xz only: computed once per vertical line. */
    struct TerrainColumn {
        glm::vec2 xz = {};
        float height = 0;   // base height
        float mountain = 0;
        InlandWater water = {};
        float swamp = 0;

        // 0 .. 1, ground without lumps (climate::calm)
        float calm = 0;
        float mantleCeiling = 0;
        Cliff cliff = {};
        CaveMouth mouth = {};
        Mine mine = {};
    };

    inline TerrainColumn terrain_column(const glm::vec2 xz, const uint32_t seed) {
        TerrainColumn column = {.xz = xz};
        ZoneGround ground;
        column.height = base_height_water(xz, seed, &column.mountain, column.water, column.cliff, ground);
        column.swamp = swamp_weight(column.height, ground.swamp);
        column.calm = ground.calm;
        column.mantleCeiling = std::min(mantle_ceiling(xz, seed), column.height - 250.0f);
        column.mouth = cave_mouth(xz, column.cliff, seed);
        column.mine = mine_at(xz, seed);
        return column;
    }

    /** 3D noise part of the density: moves the surface up to +-31 m away from the base height. */
    inline float terrain_noise(const TerrainColumn &column, const float y, const uint32_t seed) {
        const glm::vec3 p = {column.xz.x, y, column.xz.y};
        float noise = fbm(p / 35.0f, 3, seed + 4u) * (1.2f + column.mountain * 1.2f) * glm::mix(1.0f, 0.14f, std::max(column.swamp, column.calm)) *
                      glm::mix(1.0f, 0.3f, column.water.weight);
        if (column.swamp > 0.0f) noise += column.swamp * gradient_noise(p / 6.0f, seed + 5u) * 0.07f; // hummocks ~0.6 m
        return noise;
    }

    /**
     * Distance (m) to the nearest line where two noises are both 0, a = gradient_noise_slope of the one, b = of the other,
     * scale: m per lattice cell. First order, exact near the line: passages around it keep their width, |a| + |b| makes
     * sheets where the noises change slowly and threads thinner than the grid where they change fast.
     */
    inline float line_distance(const glm::vec4 a, const glm::vec4 b, const float scale) {
        // the shortest step to both zeros at once, by the inverse of the 2 x 2 matrix of the products of the gradients
        const glm::vec3 da = glm::vec3(a), db = glm::vec3(b);
        const float aa = glm::dot(da, da) + 0.02f, bb = glm::dot(db, db) + 0.02f, ab = glm::dot(da, db);
        return scale * std::sqrt(std::max((a.w * a.w * bb - 2.0f * a.w * b.w * ab + b.w * b.w * aa) / (aa * bb - ab * ab), 0.0f));
    }

    /**
     * Rooms and passages of the noise caves: open below 0. offset moves the walls by about that many metres (> 0: more
     * rock); the two fields have different slopes, so each gets its own factor. w: radius of the passages (m), none gets
     * thinner than MIN_PASSAGE: the grid of 1 to 2 m would tear it into pieces.
     * Cave coordinates are scaled by reciprocals: GPUs round divisions differently, and these terms amplify it.
     */
    inline float cave_core(const glm::vec3 q, const float w, const float roomThreshold, const float offset,
                               const uint32_t seed) {
        const float room = (roomThreshold - gradient_noise(q * (1.0f / 95.0f), seed + 10u)) * 12.5f + offset * 0.16f;
        constexpr float SCALE = 60.0f, MIN_PASSAGE = 2.8f;
        const glm::vec4 s1 = gradient_noise_slope(q * (1.0f / SCALE), seed + 11u);
        const glm::vec4 s2 = gradient_noise_slope(q * (1.0f / SCALE) + glm::vec3(17.3f, 5.1f, -9.7f), seed + 12u);
        const float passage = (line_distance(s1, s2, SCALE) - std::max(w - offset, MIN_PASSAGE)) * 0.5f;

        // rounded where a passage meets a room: no blades of rock between them
        const float k = std::max(0.5f - std::abs(room - passage), 0.0f);

        // no deeper: the sealed ground below the surface and the sea has to hold above the largest rooms
        return std::max(std::min(room, passage) - 0.5f * k * k, -1.8f);
    }

    /**
     * Vast halls, wider than high: open below 0. vast: 0 .. 1, how far inside of a zone of halls; offset as in cave_core.
     * They close toward the surface (none above ~27 m of depth): only the cenotes open to the sky.
     */
    inline float cave_hall(const glm::vec3 q, const float vast, const float depth, const float offset, const uint32_t seed) {
        const float noise = gradient_noise(q * glm::vec3(1.0f, 1.5f, 1.0f) * (1.0f / 150.0f), seed + 130u);
        return (0.60f - 0.34f * vast - noise) * 18.0f + offset * 0.16f + std::max(0.0f, 80.0f - depth) * 0.25f;
    }

    /**
     * Noise caves (CAVE_DESIGN.md): winding passages of changing width, ledges along the rock beds, rough walls (only what
     * the 2 m grid can hold, finer relief is shaded) and floors levelled by sediment. Zones of ~600 m differ in size:
     * tight passages, rooms and passages, vast halls (TERRAIN_SHAPE_DESIGN.md).
     */
    inline float cave_shape(const glm::vec3 p, const float depth, const uint32_t seed) {
        const glm::vec3 q = p + 12.0f * glm::vec3(gradient_noise(p * (1.0f / 45.0f), seed + 120u), 0.5f * gradient_noise(p * (1.0f / 45.0f), seed + 121u),
                                 gradient_noise(p * (1.0f / 45.0f), seed + 122u));
        const float zone = gradient_noise(p * (1.0f / 600.0f), seed + 129u);
        const float narrow = 1.0f - glm::smoothstep(-0.2f, 0.0f, zone);
        const float w = (3.5f + 5.5f * glm::smoothstep(-0.35f, 0.45f, gradient_noise(p * (1.0f / 90.0f), seed + 123u))) *
                        (1.0f - 0.35f * narrow);
        const float roomThreshold = 0.36f + 0.14f * narrow + 0.12f * glm::smoothstep(500.0f, 9000.0f, depth); // rooms widen with depth
        // beds of ~11 m, wavy, missing in places: hard ones stand out of the wall
        const float bed = glm::fract(p.y * (1.0f / 11.0f) + 1.6f * gradient_noise(p * (1.0f / 60.0f), seed + 124u));
        const float ledges = (glm::smoothstep(0.1f, 0.4f, bed) - glm::smoothstep(0.8f, 1.0f, bed) - 0.6f) * 1.6f *
                       glm::smoothstep(-0.3f, 0.3f, gradient_noise(p * (1.0f / 75.0f), seed + 126u));
        const float crags = (0.4f - 2.0f * std::abs(gradient_noise(p * (1.0f / 9.0f), seed + 125u))) * 1.8f;
        float d = cave_core(q, w, roomThreshold, ledges + crags, seed);
        // sediment: a gently rolling plane every 16 m, filled up to where the cave bottom lies less than FILL below it
        constexpr float SPACING = 16.0f, FILL = 6.0f;
        const float lift = 2.5f * gradient_noise(glm::vec3(p.x * (1.0f / 40.0f), 0.5f, p.z * (1.0f / 40.0f)), seed + 127u);
        const float plane = std::ceil((p.y - lift - 2.0f) / SPACING) * SPACING + lift;

        // -2 .. 14 m
        const float under = plane - p.y;

        // the same slope on both sides of the surface, or the mesh would snap it to the grid. Steep from 1.5 m outside of the
        // layer on: below any cave value where the plane changes, so the density stays continuous
        const float fill = std::min(under, FILL + 1.0f - under);
        const float layer = std::min(fill * 0.55f, fill * 12.0f + 17.0f);
        if (layer > d) {
            const float bottom = cave_core(q + glm::vec3(0.0f, under - FILL, 0.0f), w, roomThreshold, 0.0f, seed);
            d = std::max(d, std::min(layer, bottom * 1.5f));
        }
        // after the sediment: its layers would fill the halls
        const float vast = glm::smoothstep(0.05f, 0.25f, zone);
        if (vast > 0.0f) d = std::min(d, cave_hall(q, vast, depth, ledges + crags, seed));
        return d;
    }

    /** Moisture of the cave rock: 0 dry .. 1 wet. */
    inline float cave_wetness(const glm::vec3 p, const uint32_t seed) {
        return glm::smoothstep(-0.25f, 0.35f, gradient_noise(p / 60.0f, seed + 128u));
    }

    /** Share of limestone at p, 1 above the granite (the layer boundary of strataAlbedo, terrain_shading.glsl). */
    inline float limestone_weight(const glm::vec3 p) {
        return 1.0f - glm::smoothstep(1200.0f, 1800.0f, -p.y + 300.0f * gradient_noise(p / 900.0f, 51u));
    }

    /** Density without the caves (the mantle cavern included). */
    inline float rock_density(const TerrainColumn &column, const float y, const uint32_t seed) {
        const Cliff &cliff = column.cliff;
        const float noise = terrain_noise(column, y, seed);
        float d = (column.height - y) * 0.12f + noise;
        if (cliff.rise > 0.0f && std::abs(cliff.line.distance) < CLIFF_REACH) {
            const float wall = (cliff.line.distance + cliff_bulge(cliff, {column.xz.x, y, column.xz.y}, seed)) * 0.4f;
            const float foot = (cliff.low - y) * 0.12f + noise;
            d = std::max(foot, std::min(foot + cliff.rise * 0.12f, wall));
        }
        return std::min(d, std::max(y - column.mantleCeiling, Constants::MANTLE_FLOOR - y) * 0.12f);
    }

    /** Cuts the caves into the rock density d; never raises it. */
    inline float carve_caves(const TerrainColumn &column, const float y, const float d, const uint32_t seed,
                             const float caveWeight = 1.0f) {
        const glm::vec3 p = {column.xz.x, y, column.xz.y};
        const float h = column.height;
        const float depth = h - y;
        const Cliff &cliff = column.cliff;
        const CaveMouth &mouth = column.mouth;
        float region = glm::smoothstep(-0.1f, 0.2f, gradient_noise(p / 420.0f, seed + 13u));
        float wider = 0.0f;
        if (mouth.open > 0.0f) {
            // caves around the hall behind an entrance, also where the rock has none, and wide enough to join it
            const glm::vec3 q = {mouth.along - MOUTH_LENGTH, y - cliff.low + MOUTH_DROP, mouth.across};
            const float around = mouth.open * (1.0f - glm::smoothstep(50.0f, 120.0f, glm::length(q)));
            region = std::max(region, around);
            wider = 1.2f * around;
        }
        // the penalty grows without bound toward the region's edge: skipping the caves beyond it leaves no step
        const float shape = region > 0.0f ? cave_shape(p, depth, seed) + 3.0f * (1.0f / region - 1.0f) - wider : 1000.0f;
        float cave = std::min(shape, std::min(std::min(fissure_density(p, seed), squeeze_density(p, seed)), lava_tube_density(p, seed)));
        cave += (1.0f - glm::smoothstep(-2.0f, 6.0f, h)) * 8.0f * (1.0f - glm::smoothstep(60.0f, 120.0f, depth));
        cave += std::max(0.0f, 9.0f - depth) * 0.45f;

        // the wall of a cliff stays closed too: only its entrances open to the outside
        const bool atWall = cliff.rise > 0.0f && std::abs(cliff.line.distance) < CLIFF_REACH;
        if (atWall) {
            cave += std::max(0.0f, std::min(CLIFF_REACH - cliff.line.distance, y - cliff.low + 9.0f)) * 0.45f;
        }
        cave += std::max(0.0f, Constants::MANTLE_LAVA_LEVEL - y) * 0.5f;

        // under the sea no one digs
        if (h > 6.0f) cave = std::min(cave, mine_density(column.mine, y, depth, atWall || column.water.weight > 0.0f ? 1.0f : 0.0f));
        return std::min(d, glm::mix(d + 1.0f, cave, caveWeight));
    }

    /** Hollows that open to the surface, meshed up to pits_for_voxel: cenotes and cave entrances. */
    inline float hollow_density(const TerrainColumn &column, const float y, const uint32_t seed) {
        const glm::vec3 p = {column.xz.x, y, column.xz.y};
        return std::min(pit_density(p, column.height, column.water.reach, seed), mouth_density(column.mouth, column.cliff, p, seed));
    }

    /** terrain_density on a precomputed column. voxel: of the finest level that uses the point, decides which hollows exist. */
    inline float terrain_density(const TerrainColumn &column, const float y, const uint32_t seed,
                                 const float voxel = Constants::BASE_VOXEL) {
        float d = rock_density(column, y, seed);
        if (pits_for_voxel(voxel)) d = std::min(d, hollow_density(column, y, seed));
        const float caveWeight = cave_weight_for_voxel(voxel);
        return caveWeight <= 0.0f ? d : carve_caves(column, y, d, seed, caveWeight);
    }

    inline float terrain_density(const glm::vec3 p, const uint32_t seed, const float voxel = Constants::BASE_VOXEL) {
        return terrain_density(terrain_column({p.x, p.z}, seed), p.y, seed, voxel);
    }

    /** terrain_density > 0 with full caves; open air needs no cave evaluation, as caves only remove rock. */
    inline bool is_solid(const TerrainColumn &column, const float y, const uint32_t seed) {
        const float d = rock_density(column, y, seed);
        return d > 0.0f && hollow_density(column, y, seed) > 0.0f && carve_caves(column, y, d, seed) > 0.0f;
    }

    /**
     * Mirrors finestVoxelAt in chunk_density.comp: points on or inside the next finer level's region (hole, given by
     * its world min and that level's voxel, 0 = none) use the finer level's voxel size.
     */
    inline float finest_voxel_at(const glm::vec3 p, const float voxel, const glm::vec4 hole) {
        if (hole.w > 0.0f) {
            const glm::vec3 lo = glm::vec3(hole);
            const glm::vec3 hi = lo + static_cast<float>(merutilm::biome::Constants::HOLE_CHUNKS * merutilm::biome::Constants::CHUNK_CELLS) * voxel;
            if (glm::all(glm::greaterThanEqual(p, lo)) && glm::all(glm::lessThanEqual(p, hi))) return hole.w;
        }
        return voxel;
    }

    /** Value written by chunk_density.comp at padded sample s (cell coordinate s - 1). */
    inline float chunk_sample(const glm::ivec3 s, const glm::vec3 origin, const float voxel, const uint32_t seed,
                              const glm::vec4 hole = glm::vec4(0.0f)) {
        const glm::vec3 p = origin + (glm::vec3(s) - 1.0f) * voxel;
        return terrain_density(p, seed, finest_voxel_at(p, voxel, hole));
    }

    /**
     * Top of the first rock below y, NaN without one above lowest; y itself lies in the open. Rock thinner than half a
     * metre does not count: the mesh does not show it. step: m, thicker rock is always found
     */
    inline float rock_below(const TerrainColumn &column, float y, const float lowest, const float step, const uint32_t seed) {
        constexpr float THINNEST = 0.5f;
        while (y > lowest) {
            if (is_solid(column, y, seed)) {
                float lo = y, hi = y + step;
                for (uint32_t i = 0; i < 12; ++i) {
                    const float mid = 0.5f * (lo + hi);
                    (is_solid(column, mid, seed) ? lo : hi) = mid;
                }
                const float top = 0.5f * (lo + hi);
                if (is_solid(column, top - THINNEST, seed)) return top;
            }
            y -= step;
        }
        return std::nanf("");
    }

    // m below the ground where the search for its surface ends, except in pits
    inline constexpr float SURFACE_SEARCH = 80.0f;

    /**
     * Highest solid point below the sky at (x, z): the surface a walker stands on (cave ceilings excluded because the
     * search starts above the surface and stops at the first solid sample).
     */
    inline float surface_height(const TerrainColumn &column, const uint32_t seed) {
        const bool wall = column.cliff.rise > 0.0f && std::abs(column.cliff.line.distance) < CLIFF_REACH;
        const float h = wall ? column.cliff.low : column.height;

        // above any possible surface (noise margin 31 m), also on the ledges that lean over the foot of a cliff
        const float highest = h + 34.0f + (wall ? column.cliff.rise : 0.0f);

        // a pit goes down farther than the noise, and may end in a cave
        float lowest = h - SURFACE_SEARCH;
        Doline dl;
        if (doline_at(column.xz, seed, dl) && dl.pitDepth > 0.0f) lowest = std::min(lowest, column.height - dl.pitDepth - 400.0f);
        const float top = rock_below(column, highest, lowest, 1.0f, seed);
        return std::isnan(top) ? lowest : top;
    }

    inline float surface_height(const float x, const float z, const uint32_t seed) {
        return surface_height(terrain_column({x, z}, seed), seed);
    }

    /** Highest solid point at most maxDrop below y (cave floors when walking underground); NaN if none. */
    inline float floor_below(const float x, const float y, const float z, const uint32_t seed, const float maxDrop) {
        return rock_below(terrain_column({x, z}, seed), y, y - maxDrop, 0.5f, seed);
    }
} // namespace merutilm::biome::calc
