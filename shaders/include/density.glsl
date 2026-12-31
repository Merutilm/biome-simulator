//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// Terrain density d(p): positive = solid. Mirrors src/terrain/Density.hpp line by line (CPU reference).
// Any change here must be applied there too, or the CPU/GPU validation fails.

#ifndef DENSITY_GLSL
#define DENSITY_GLSL

#include "biome_table.glsl"

uint finishHash(uint h) {
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}

uint hashLattice(ivec3 c, uint seed) {
    return finishHash(uint(c.x) * 0x8da6b343u ^ uint(c.y) * 0xd8163841u ^ uint(c.z) * 0xcb1ab31fu ^ seed * 0x165667b1u);
}

// dot product of f with one of the 12 edge directions: one component dropped, the signs of the others from the hash
float gradDot(uint h, vec3 f) {
    uint axis = h % 3u;
    // clear hash bit = negative: moved to the sign bit
    vec3 g = uintBitsToFloat(floatBitsToUint(f) ^ (~uvec3(h << 29, h << 28, h << 27) & 0x80000000u));
    return axis == 0u ? g.y + g.z : (axis == 1u ? g.x + g.z : g.x + g.y);
}

/** Gradient noise at the fraction f of a lattice cell (fine noise far from the origin: the cell stays an integer). */
float gradientNoise(ivec3 cell, vec3 f, uint seed) {
    uvec3 i = uvec3(cell);
    vec3 g = f - 1.0;
    vec3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);

    // hashLattice of the 8 corners, the products of each axis shared
    uvec2 hx = i.x * 0x8da6b343u + uvec2(0u, 0x8da6b343u);
    uvec2 hy = i.y * 0xd8163841u + uvec2(0u, 0xd8163841u);
    uvec2 hz = (i.z * 0xcb1ab31fu + uvec2(0u, 0xcb1ab31fu)) ^ (seed * 0x165667b1u);
    uvec4 hyz = uvec4(hy.x ^ hz.x, hy.y ^ hz.x, hy.x ^ hz.y, hy.y ^ hz.y);

    float x00 = mix(gradDot(finishHash(hx.x ^ hyz.x), f), gradDot(finishHash(hx.y ^ hyz.x), vec3(g.x, f.yz)), u.x);
    float x10 = mix(gradDot(finishHash(hx.x ^ hyz.y), vec3(f.x, g.y, f.z)), gradDot(finishHash(hx.y ^ hyz.y), vec3(g.xy, f.z)), u.x);
    float x01 = mix(gradDot(finishHash(hx.x ^ hyz.z), vec3(f.xy, g.z)), gradDot(finishHash(hx.y ^ hyz.z), vec3(g.x, f.y, g.z)), u.x);
    float x11 = mix(gradDot(finishHash(hx.x ^ hyz.w), vec3(f.x, g.yz)), gradDot(finishHash(hx.y ^ hyz.w), g), u.x);
    return mix(mix(x00, x10, u.y), mix(x01, x11, u.y), u.z);
}

float gradientNoise(vec3 p, uint seed) {
    vec3 fl = floor(p);
    return gradientNoise(ivec3(fl), p - fl, seed);
}

/** The edge direction of a hash: gradDot(h, f) == dot(gradDirection(h), f). */
vec3 gradDirection(uint h) {
    uint axis = h % 3u;
    vec3 signs = vec3((uvec3(h, h >> 1, h >> 2) & 4u) >> 1) - 1.0;
    return vec3(axis == 0u ? 0.0 : signs.x, axis == 1u ? 0.0 : signs.y, axis == 2u ? 0.0 : signs.z);
}

/**
 * gradientNoise and its exact derivative: xyz = gradient per lattice cell, w = value. Costs little more than the value,
 * differences of neighbouring values cost three or four times as much.
 */
vec4 gradientNoiseSlope(ivec3 cell, vec3 f, uint seed) {
    vec3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    vec3 du = 30.0 * f * f * (f * (f - 2.0) + 1.0);
    vec4 weights = vec4((1.0 - u.y) * (1.0 - u.z), u.y * (1.0 - u.z), (1.0 - u.y) * u.z, u.y * u.z);

    // values at the corners (y, z) = 00, 10, 01, 11: at x = 0 and x = 1
    vec4 low, high;
    vec3 slope = vec3(0.0);
    for (int i = 0; i < 4; ++i) {
        ivec3 corner = ivec3(0, i & 1, i >> 1);
        vec3 d0 = gradDirection(hashLattice(cell + corner, seed));
        vec3 d1 = gradDirection(hashLattice(cell + corner + ivec3(1, 0, 0), seed));
        vec3 from = f - vec3(corner);
        low[i] = dot(d0, from);
        high[i] = dot(d1, from) - d1.x;
        slope += weights[i] * mix(d0, d1, u.x);
    }
    vec4 across = mix(low, high, u.x);
    slope += du * vec3(dot(high - low, weights), mix(across.y - across.x, across.w - across.z, u.z),
                       mix(across.z - across.x, across.w - across.y, u.y));
    return vec4(slope, dot(across, weights));
}

vec4 gradientNoiseSlope(vec3 p, uint seed) {
    vec3 fl = floor(p);
    return gradientNoiseSlope(ivec3(fl), p - fl, seed);
}

float fbm(vec3 p, int octaves, uint seed) {
    float sum = 0.0;
    float amp = 1.0;
    float norm = 0.0;
    for (int o = 0; o < octaves; ++o) {
        sum += amp * gradientNoise(p, seed + uint(o) * 101u);
        norm += amp;
        amp *= 0.5;
        p *= 2.0;
    }
    return sum / norm;
}

const float MAX_OCEAN_DEPTH = 14600.0; // trench floors; the mantle cavern stays >= 250 m below the seabed

// ---- karst: limestone lowlands get dolines (closed depressions, every LOD); some open into cenote pits (LOD 0 .. 2) ----
const float KARST_CELL = 300.0;

struct Doline {
    vec2 centre;
    float radius;   // 25 .. 65 m (+ <= 8 m warp: stays inside its cell)
    float depth;    // 8 .. 30 m
    float pitDepth; // 0 (no pit) or 60 .. 500 m
};

bool dolineAt(vec2 xz, uint seed, out Doline dl) {
    ivec2 cell = ivec2(floor(xz / KARST_CELL));
    uint h = hashLattice(ivec3(cell.x, 7, cell.y), seed + 50u);
    dl.centre = (vec2(cell) + 0.25 + 0.5 * vec2(float((h >> 8) & 255u), float((h >> 16) & 255u)) / 255.0) * KARST_CELL;
    dl.radius = 25.0 + 40.0 * float((h >> 24) & 15u) / 15.0;
    dl.depth = 8.0 + 22.0 * float((h >> 4) & 15u) / 15.0;
    dl.pitDepth = (h >> 28) < 6u ? 60.0 + 440.0 * float((h >> 20) & 15u) / 15.0 : 0.0;
    return (h & 255u) < 80u; // ~31% of cells
}

// irregular rim: the distance is measured in a noise-warped plane
vec2 dolineOffset(vec2 xz, vec2 centre, uint seed) {
    return xz - centre + vec2(gradientNoise(vec3(xz / 35.0, 9.5), seed + 51u),
                              gradientNoise(vec3(xz / 35.0, 10.5), seed + 51u)) * 8.0;
}

float karstMask(vec2 xz, float landHeight, uint seed) {
    return smoothstep(4.0, 12.0, landHeight) * smoothstep(-0.1, 0.2, gradientNoise(vec3(xz / 2500.0, 11.5), seed + 52u));
}

// Base surface height from the 2D climate-like parameters (continentalness C, erosion E, weirdness W).
// ---------------- climate fields (src/terrain/Density.hpp) ----------------
// Continental scale at one point: oceans and plateaus about 1000 km wide.
struct Continent {
    float ocean;    // -1 .. 1: < -0.1 ocean basins, > 0.3 far inland
    float deep;     // 0 .. 1: the continental slope down to the sea floor, without the gulfs of ocean
    float plateau;  // the land is raised by this (m)
    float flatness; // 1: the plateau height is the same all around, 0: on its slope
};

// How far inside of a continent, about -1 .. 1. The world starts at the origin: within ~85 km always the value of a
// coastal lowland, whatever the seed (and no noise to compute), blending into the noise over the next 200 km.
float continentCore(vec2 xz, uint seed) {
    const float HOME_RADIUS = 200000.0, HOME_CORE = 0.06;
    float home = min(1.2 * exp(-dot(xz, xz) / (HOME_RADIUS * HOME_RADIUS)), 1.0);
    if (home >= 1.0) return HOME_CORE;
    return mix(fbm(vec3(xz / 1300000.0, 15.5), 3, seed + 43u) * 1.6, HOME_CORE, home);
}

// 50 km noise: gulfs, islands and inland seas along the coasts of the continents
float oceanNoise(vec2 xz, uint seed) {
    return fbm(vec3(xz / 50000.0, 6.5), 3, seed + 40u) * 1.6;
}

// height of the plateau at xz (only inside the continents); flatness as in Continent
float plateauHeight(vec2 xz, float core, float ocean, uint seed, out float flatness) {
    const float HEIGHT = 5000.0, MARGIN = 0.05;
    flatness = 1.0;
    float inner = (core - 0.08) / 0.17;
    if (inner <= -MARGIN) return 0.0;
    float high = (fbm(vec3(xz / 1100000.0, 16.5), 4, seed + 44u) * 1.6 + 0.05 * ocean - 0.02) / 0.14;
    float lowest = min(high, inner);
    flatness = smoothstep(0.0, MARGIN, max(-lowest, lowest - 1.0));
    return HEIGHT * smoothstep(0.0, 1.0, high) * smoothstep(0.0, 1.0, inner);
}

// rises and falls of the plateaus: 1000 m, about 60 km apart, slopes of about 2 degrees. plateau: height of the plateau
float plateauSwell(vec2 xz, float plateau, uint seed) {
    if (plateau <= 0.0) return 0.0;
    float n = fbm(vec3(xz / 32000.0, 17.5), 2, seed + 47u);
    return 1000.0 * smoothstep(1500.0, 5000.0, plateau) * smoothstep(-0.45, 0.45, n);
}

Continent continent(vec2 xz, uint seed) {
    float core = continentCore(xz, seed);
    float ocean = oceanNoise(xz, seed);
    Continent result;
    result.ocean = clamp(0.45 * ocean + 2.2 * core + 0.12, -1.0, 1.0);
    result.deep = smoothstep(0.02, 0.2, -(0.1 * ocean + 2.2 * core + 0.12));
    result.plateau = plateauHeight(xz, core, ocean, seed, result.flatness);
    return result;
}

// m, features of the temperature and the humidity
const float CLIMATE_SCALE = 120000.0;

// m, distance of the centres of the biome zones; two zones blend over the second distance at their border
const float ZONE_CELL = 29000.0;
const float ZONE_BORDER = 1000.0;

// Temperature brought to sea level (callers subtract 6.5 deg C per km of height). Plateaus heat the air above them:
// half of the lapse over their height is given back. level: the height of the land without mountains and hills.
float climateTemperatureSea(vec2 xz, uint seed, out float level) {
    float core = continentCore(xz, seed);
    float flatness;
    float plateau = core > 0.08 ? plateauHeight(xz, core, oceanNoise(xz, seed), seed, flatness) : 0.0;
    level = plateau + plateauSwell(xz, plateau, seed);
    return 10.0 + 24.0 * clamp(fbm(vec3(xz / CLIMATE_SCALE, 11.5), 2, seed + 70u) * 2.0, -1.0, 1.0) + 0.00325 * plateau;
}

// highest terrain (m); the plateaus and the ranges on them share it
const float MAX_HEIGHT = 15000.0;

// m, how high the crests of the mountain ranges (250 km mask) may rise at xz: up to 4.5 km, in the cores of the highest ranges
// 1.1 * MAX_HEIGHT. inland: 0 .. 1, range: 0 .. 1, the mask
float rangeSize(vec2 xz, float inland, uint seed, out float range) {
    float r = fbm(vec3(xz / 250000.0, 14.5), 3, seed + 80u) * 1.6;
    range = smoothstep(0.05, 0.45, r) * inland;
    return range * (4500.0 + (1.1 * MAX_HEIGHT - 4500.0) * smoothstep(0.55, 0.85, r));
}

float rangeInland(float ocean) { return smoothstep(-0.05, 0.3, ocean); }

// m, the height of the land around xz as the wind of the weather feels it: plateaus and whole ranges, no single summit
float barrierHeight(vec2 xz, uint seed) {
    Continent at = continent(xz, seed);
    float inland = rangeInland(at.ocean);
    float range;
    float crests = inland > 0.0 ? rangeSize(xz, inland, seed, range) : 0.0;
    return at.plateau + 0.4 * crests * (1.0 - at.plateau / MAX_HEIGHT);
}

// What the mountains do to the humidity (mountain_humidity in Density.hpp): where the wind has to climb them, its clouds rain
// out, and behind them the air is dry. The biomes, the rain and the clouds follow from the same humidity. -0.45 .. 0.35
float mountainHumidity(vec2 xz, uint seed) {
    // m along WIND_DIRECTION: here, behind, far behind, farthest, ahead
    float at[5];
    [[dont_unroll]] for (int i = 0; i < 5; ++i) {
        float along = i == 0 ? 0.0 : i == 1 ? -22000.0 : i == 2 ? -50000.0 : i == 3 ? -85000.0 : 22000.0;
        at[i] = barrierHeight(xz + along * vec2(0.8, 0.6), seed);
    }

    // the farther behind the mountains, the more of the moisture is back
    float crest = max(max(at[1] - at[0], 0.85 * (at[2] - at[0])), 0.6 * (at[3] - at[0]));
    float dry = smoothstep(300.0, 1800.0, crest);
    float climb = max(at[4], at[0]) - at[1];
    return 0.35 * smoothstep(200.0, 1200.0, climb) * (1.0 - dry) - 0.45 * dry;
}

float climateHumidity(vec2 xz, uint seed) {
    return clamp(0.5 + 1.4 * fbm(vec3(xz / CLIMATE_SCALE, 12.5), 2, seed + 71u) + mountainHumidity(xz, seed), 0.0, 1.0);
}

// Kind of the ground, -1: old, worn and full of limestone .. 1: young and volcanic. 180 km features.
float climateGeology(vec2 xz, uint seed) {
    return clamp(fbm(vec3(xz / 180000.0, 13.5), 2, seed + 72u) * 2.0, -1.0, 1.0);
}

// The zones around one point, the nearest first (Density.hpp, WORLD_SCALE_DESIGN.md 4)
struct ZoneWeights {
    vec2 centres[3];
    vec3 weights; // of the nearest: 1; more than 0 only near a border

    // m, how much farther away than the nearest centre
    vec3 beyond;
};

// the biomes of the zones at one point (climate.glsl: zoneAt), as kept in the surface cache
struct BiomeZone {
    // biome, + ZONE_YOUNG, + ZONE_SWAMPY (biome_table.glsl)
    uint first;
    uint second;
    float blend; // weight of the second (0 .. 0.5)
    float level; // height of the land without mountains and hills (m)
};
const float ZONE_ROW = 0.8660254;

// centre of a zone (column, row) in the turned coordinates of zonePlace
vec2 zoneCentre(ivec2 cell, uint seed) {
    uint h = hashLattice(ivec3(cell.x, 13, cell.y), seed + 73u);
    vec2 moved = 0.54 * vec2(float(h & 1023u), float((h >> 10) & 1023u)) / 1023.0 - 0.27;
    return (vec2(float(cell.x) + 0.5 * float(cell.y & 1), float(cell.y) * ZONE_ROW) + moved) * ZONE_CELL;
}

// the world turned by 33 degrees, so that no row of zones runs along an axis; zoneUnturn goes back
vec2 zoneTurn(vec2 v) { return vec2(0.8387 * v.x - 0.5446 * v.y, 0.5446 * v.x + 0.8387 * v.y); }

vec2 zoneUnturn(vec2 v) { return vec2(0.8387 * v.x + 0.5446 * v.y, -0.5446 * v.x + 0.8387 * v.y); }

// xz among the zone centres: turned, and moved by up to about 6 km so that the borders wind
vec2 zonePlace(vec2 xz, uint seed) {
    vec2 wide = vec2(gradientNoise(vec3(xz / 30000.0, 14.5), seed + 74u), gradientNoise(vec3(xz / 30000.0, 15.5), seed + 74u));
    vec2 fine = vec2(fbm(vec3(xz / 9000.0, 16.5), 2, seed + 75u), fbm(vec3(xz / 9000.0, 17.5), 2, seed + 75u));
    return zoneTurn(xz) + wide * 9000.0 + fine * 4500.0;
}

ZoneWeights zoneWeights(vec2 xz, uint seed) {
    vec2 place = zonePlace(xz, seed);
    int row = int(floor(place.y / (ZONE_CELL * ZONE_ROW) + 0.5));
    ZoneWeights zones;
    vec3 nearest = vec3(1e9);
    [[dont_unroll]] for (int i = 0; i < 9; ++i) {
        int r = row + i / 3 - 1;
        int column = int(floor(place.x / ZONE_CELL - 0.5 * float(r & 1) + 0.5));
        vec2 centre = zoneCentre(ivec2(column + i % 3 - 1, r), seed);
        float d = distance(place, centre);
        if (d < nearest.x) {
            nearest = vec3(d, nearest.xy);
            zones.centres[2] = zones.centres[1];
            zones.centres[1] = zones.centres[0];
            zones.centres[0] = centre;
        } else if (d < nearest.y) {
            nearest = vec3(nearest.x, d, nearest.y);
            zones.centres[2] = zones.centres[1];
            zones.centres[1] = centre;
        } else if (d < nearest.z) {
            nearest.z = d;
            zones.centres[2] = centre;
        }
    }
    zones.beyond = nearest - nearest.x;
    zones.weights = 1.0 - smoothstep(vec3(0.0), vec3(ZONE_BORDER), zones.beyond);
    for (int i = 0; i < 3; ++i) zones.centres[i] = zoneUnturn(zones.centres[i]);
    return zones;
}

// the biome of the zone with this centre, with its flags (biome_table.glsl)
uint zoneBiome(vec2 centre, uint seed) {
    float level;
    float t = climateTemperatureSea(centre, seed, level);
    return zoneBiomeOf(t, level, climateHumidity(centre, seed), climateGeology(centre, seed));
}

// what the zones do to the shape of the ground at one point
struct ZoneGround {
    // of the zone the point lies in
    uint biome;

    // 0 .. 1, how much of the biome's own relief is there: none at the border of the zone
    float fade;

    // shares of the swampy zones and of the calm ones (calmBiome)
    float swamp;
    float calm;
};
const ZoneGround NO_ZONE = ZoneGround(BIOME_GRASSLAND, 0.0, 0.0, 0.0);

ZoneGround zoneGround(vec2 xz, uint seed) {
    // the difference of the distances to two centres changes by about 2 m per m walked: 1.5 km
    const float RELIEF_FADE = 3000.0;
    ZoneWeights zones = zoneWeights(xz, seed);
    ZoneGround ground = ZoneGround(BIOME_GRASSLAND, 1.0, 0.0, 0.0);
    float total = 0.0;
    [[dont_unroll]] for (int i = 0; i < 3; ++i) {
        bool nearby = i == 0 || (shapedBiome(ground.biome) && zones.beyond[i] < RELIEF_FADE);
        if (nearby || zones.weights[i] > 0.0) {
            uint zone = zoneBiome(zones.centres[i], seed);
            uint biome = zone % ZONE_YOUNG;
            if (i == 0) ground.biome = biome;
            else if (biome != ground.biome) ground.fade *= smoothstep(0.0, RELIEF_FADE, zones.beyond[i]);
            total += zones.weights[i];
            if ((zone & ZONE_SWAMPY) != 0u) ground.swamp += zones.weights[i];
            if (calmBiome(biome)) ground.calm += zones.weights[i];
        }
    }
    ground.swamp /= total;
    ground.calm /= total;
    if (!shapedBiome(ground.biome)) ground.fade = 0.0;
    return ground;
}

// share of the calm zones (calmBiome) at a point of the surface cache
float calmShare(BiomeZone zone) {
    return (calmBiome(zone.first % ZONE_YOUNG) ? 1.0 - zone.blend : 0.0) + (calmBiome(zone.second % ZONE_YOUNG) ? zone.blend : 0.0);
}

// share of the swampy zones
float swampShare(BiomeZone zone) {
    return (zone.first >= ZONE_SWAMPY ? 1.0 - zone.blend : 0.0) + (zone.second >= ZONE_SWAMPY ? zone.blend : 0.0);
}

// swamps: the low ground of the swamp zones; flat hummocky relief with standing water at base + SWAMP_WATER_OFFSET
const float SWAMP_WATER_OFFSET = 0.15;

// m, between two heights that decide how steep the ground of a swamp is
const float SWAMP_SPAN = 8.0;

/** 0 .. 1, how much water stays on ground of this slope (m per m) of the base height: from a hillside it runs off. */
float swampStanding(float slope) { return 1.0 - smoothstep(0.03, 0.08, slope); }

/** m, the standing water of a swamp; share: 0 .. 1 of it is there. It sinks into the hollows and then below the ground. */
float swampLevel(float base, float share) { return base + mix(-3.0, SWAMP_WATER_OFFSET, share); }

/** 0 .. 1, swampStanding of the rule for the biome: upY of the ground with its hummocks. */
float swampFlat(float upY) { return smoothstep(0.90, 0.96, upY); }

// degC of the air: below it lakes and slow rivers are frozen, about where snow stays on the ground (snowOnGround)
const float LAKE_FREEZES = -5.0;

float swampWeight(float base, float share) {
    return share * (1.0 - smoothstep(21.0, 28.0, base)) * smoothstep(-0.5, 1.0, base);
}

// Ridged multifractal (Musgrave), each octave weighted by the previous one. ~0 .. 1. roundness 0: sharp crests; the
// larger, the rounder and the lower.
float ridgedNoise(vec2 p, int octaves, uint seed, float roundness) {
    float sum = 0.0, amplitude = 0.5, frequency = 1.0, weight = 1.0;
    for (int i = 0; i < octaves; ++i) {
        float g = gradientNoise(vec3(p * frequency, 13.5 + float(i)), seed + uint(i)) * 1.4;
        float n = 1.0 - sqrt(g * g + roundness * roundness);
        n = max(n, 0.0);
        n *= n * weight;
        weight = clamp(n * 1.8, 0.0, 1.0);
        sum += n * amplitude;
        frequency *= 2.03;
        amplitude *= 0.5;
    }
    return sum;
}

// Gully noise (src/terrain/Density.hpp gully_noise): stripes along dir, one offset set per jittered cell. ~[-1, 1].
float gullyNoise(vec2 p, vec2 dir, float wavelength, uint seed) {
    vec2 q = p / wavelength;
    vec2 fl = floor(q);
    ivec2 c = ivec2(fl);
    vec2 f = q - fl;
    vec2 perp = vec2(-dir.y, dir.x);
    float sum = 0.0, wsum = 0.0;
    for (int j = -1; j <= 1; ++j) {
        for (int i = -1; i <= 1; ++i) {
            uint h = hashLattice(ivec3(c.x + i, 9, c.y + j), seed);
            vec2 point = vec2(float(i), float(j)) + vec2(float(h & 0xFFFFu), float(h >> 16)) / 65536.0;
            vec2 d = f - point;
            float w = exp(-dot(d, d) * 2.0);
            sum += cos(dot(d, perp) * 6.2831853 * 2.0) * w;
            wsum += w;
        }
    }
    return sum / max(wsum, 1e-6);
}

// height (0 .. 1) of a crest from ridgedNoise: valley floors at 0, and no summit is cut off flat at the top
float softenCrest(float ridge) {
    float x = max((ridge - 0.2) / 0.6, 0.0);
    float x2 = x * x;
    return x / sqrt(sqrt(1.0 + x2 * x2));
}

// Mountain ranges (250 km mask) with ridged crests (40 km): peaks ~4.5 km, cores of the highest ranges up to 15 km. Only
// the peaks are steep: crests above ~8 km are sharp, below 2.5 km they are round.
float mountainRange(vec2 xz, float inland, uint seed, out float rugged) {
    rugged = 0.0;
    if (inland <= 0.0) return 0.0;
    const float CREST = 40000.0;
    float range;
    float scale = rangeSize(xz, inland, seed, range);
    if (range <= 0.0) return 0.0;
    // bent lattice: else straight ridges run along it
    vec2 bent = xz + 11500.0 * vec2(gradientNoise(vec3(xz / 30000.0, 3.5), seed + 84u),
                                    gradientNoise(vec3(xz / 30000.0, 7.5), seed + 85u));
    float coarse = ridgedNoise(bent / CREST, 2, seed + 81u, 0.0);
    float high = smoothstep(2500.0, 8000.0, pow(softenCrest(coarse), 1.5) * scale);
    float roundness = 0.25 * (1.0 - high);
    float gain = 1.0 + 9.6 * roundness * roundness; // round crests are lower: keeps the mountain area
    float crest = softenCrest(ridgedNoise(bent / CREST, 7, seed + 81u, roundness) * gain);
    rugged = range * crest * (0.35 + 0.65 * high);
    float height = pow(crest, 1.5) * scale;
    // erosion: gullies down the flanks (slope from the coarse crest field), none on the crests and valley floors nor
    // where the slope turns around (peaks, basins: the stripes would fan out), shallow on low mountains
    if (height > 30.0) {
        const float E = 400.0;
        float cx = ridgedNoise((bent + vec2(E, 0.0)) / CREST, 2, seed + 81u, 0.0);
        float cz = ridgedNoise((bent + vec2(0.0, E)) / CREST, 2, seed + 81u, 0.0);
        vec2 rise = vec2(cx - coarse, cz - coarse) / E;
        vec2 g = rise * scale * 1.6;
        float slope = length(g);
        vec2 along = g / max(slope, 1e-6);
        float gully = 0.75 * gullyNoise(xz, along, 2400.0, seed + 82u) + 0.25 * gullyNoise(xz, along, 800.0, seed + 83u);
        float flank = smoothstep(0.15, 0.7, slope) * smoothstep(0.05, 0.3, crest) * (1.0 - smoothstep(0.85, 1.0, crest)) *
                      smoothstep(0.35, 1.1, length(rise) * CREST) * mix(0.25, 1.0, high);
        height += (gully - 0.35) * flank * (60.0 + 0.006 * height);
    }
    return max(height, 0.0);
}

// land and shallow seas of 18 km: < -0.35 sea, > 0.6 the highest plains; the interior of a continent has no seas
float continentNoise(vec2 xz, Continent at, uint seed) {
    return fbm(vec3(xz / 18000.0, 0.5), 4, seed + 1u) * 1.6 + 0.4 * smoothstep(0.15, 0.6, at.ocean);
}

// height of the plains (no hills or mountains) for a value c of continentNoise
float plainHeight(float c) {
    return mix(-45.0, 6.0, smoothstep(-0.35, -0.05, c)) + smoothstep(-0.05, 0.6, c) * 240.0;
}

// low-frequency continental level (no hills or mountains): the plain the rivers run on
float continentLevel(vec2 xz, Continent at, uint seed) {
    return plainHeight(continentNoise(xz, at, seed));
}

// Hills between the plains and the 3D noise: ridges and valleys 5 km apart (in some regions of 12 km) and knolls of 1.4 km
// everywhere. c: continentNoise, relief: 0 .. 1, how hilly the place is
float hills(vec2 xz, float c, uint seed, out float relief) {
    relief = 0.0;
    float land = smoothstep(-0.15, 0.1, c);
    if (land <= 0.0) return 0.0;
    float knolls = 0.5 + 0.8 * fbm(vec3(xz / 1400.0, 3.5), 3, seed + 6u);
    float inland = smoothstep(-0.1, 0.45, c);
    if (inland > 0.0) {
        float e = fbm(vec3(xz / 12000.0, 1.5), 3, seed + 2u) * 1.6;
        float ridge = 1.0 - abs(fbm(vec3(xz / 5000.0, 2.5), 4, seed + 3u) * 1.6);
        relief = inland * (1.0 - smoothstep(-0.3, 0.5, e)) * ridge * ridge;
    }
    return 170.0 * relief + 40.0 * land * knolls;
}

// beaches: the land crosses the sea level six times as steeply as the plains around it, which are nearly level there
float steepenShore(float land) {
    float x = land / 1.2;
    return land + 6.0 * x / sqrt(1.0 + x * x);
}

// land surface before rivers and lakes, without the plateau's height (its swell included); level: the low-frequency
// continental part (no hills, mountains or swell). at: the continental scale at xz or near it
float rawLand(vec2 xz, Continent at, uint seed, out float mountain, out float level) {
    float c = continentNoise(xz, at, seed);
    level = plainHeight(c);
    float relief, rugged;
    float hill = hills(xz, c, seed, relief);

    // ranges only inland, away from the ocean basins (a large-scale mask: the coast noise would cut them); lower on
    // the plateaus, which carry them up to the same MAX_HEIGHT
    float range = mountainRange(xz, rangeInland(at.ocean), seed, rugged);
    float swell = plateauSwell(xz, at.plateau, seed);
    float h = level + hill + swell + range * (1.0 - (at.plateau + swell) / MAX_HEIGHT);
    h = steepenShore(h);
    mountain = max(0.35 * relief, rugged);
    // dolines: bowl (1 - r^2)^2, zero slope at the rim
    Doline dl;
    if (dolineAt(xz, seed, dl)) {
        vec2 o = dolineOffset(xz, dl.centre, seed);
        float r2 = dot(o, o) / (dl.radius * dl.radius);
        if (r2 < 1.0) {
            h -= dl.depth * (1.0 - r2) * (1.0 - r2) * karstMask(xz, h, seed);
        }
    }
    return h;
}

// Rivers and lakes: the net of the streams (src/terrain/Drainage.hpp) is computed on the CPU, the shaders read what lies
// around a point from a buffer (carveWater). Ice: inland water and the sea freeze in the shader (water.frag), not here.
const float LAKE_CELL = 9000.0;
const uint WATER_NONE = 0u;
const uint WATER_RIVER = 2u;
const uint WATER_LAKE = 3u;

// no water: the ground itself is molten there as far as the weight says
const uint WATER_LAVA = 4u;

// a lake in a volcano
const uint WATER_CRATER = 5u;

struct InlandWater {
    float level;  // water surface height
    float weight; // > 0: draw the water surface here (the carved ground hides it where it is above the level)
    uint kind;

    // 0 .. 1, at and near a river or a lake: the cliffs and the relief of the zones keep away from it
    float reach;

    // m/s, 0 in still water; WATER_LAVA: x: 0 .. 1, how far it has cooled into black rock
    vec2 flow;

    // 0 .. 1, on and beside lava: no snow stays there
    float heat;
};

// cliffs: metres around their line where the wall can stand
const float CLIFF_REACH = 24.0;

// steps of a rock wall, one above the other
const int WALL_STEPS = 3;

/** Line of the cliffs at a point. */
struct CliffLine {
    // m to the line, > 0 on the raised side; exact near the line only
    float distance;

    // the noise whose zero is the line, grows into the raised land
    float noise;

    // horizontal, away from the line into the raised land
    vec2 inward;
};

/** A step of the land with a wall that may lean out (terrainNoise only moves the surface by a few metres). */
struct Cliff {
    // m, ground at the foot, as if there were no cliff
    float low;

    // m the land is raised behind the line
    float rise;
    bool canyon;

    // the step of a river: a waterfall, the line is its lip and the raised side lies upstream
    bool fall;

    // m, height of the whole rock wall this is one step of; 0: no part of one
    float wall;
    CliffLine line;
};

const Cliff NO_CLIFF = Cliff(0.0, 0.0, false, false, 0.0, CliffLine(-1e9, 0.0, vec2(1.0, 0.0)));

/** m from the lip to the foot of the falling water. */
float fallReach(float drop) { return sqrt(max(drop, 0.0)); }

/** Channel and valley of a river at a point. */
struct RiverProfile {
    // m, the ground without the river
    float land;
    float halfWidth;

    // m to the centre line
    float t;
};

/** m by which the lip of a waterfall lies farther downstream here: no straight edge. */
float lipShift(vec2 xz, uint seed) {
    return 7.0 * gradientNoise(vec3(xz / 17.0, 26.5), seed + 171u) + 2.5 * gradientNoise(vec3(xz / 5.0, 27.5), seed + 172u);
}

/** The lake that may lie in a square of LAKE_CELL; false: none there. */
bool lakeInCell(ivec2 cell, uint seed, out vec2 centre, out float radius) {
    uint h = hashLattice(ivec3(cell.x, 9, cell.y), seed + 95u);
    centre = (vec2(cell) + 0.32 + 0.36 * vec2(float((h >> 8) & 255u), float((h >> 16) & 255u)) / 255.0) * LAKE_CELL;
    radius = 150.0 + 400.0 * float((h >> 24) & 15u) / 15.0;
    return (h & 255u) < 128u;
}

/** m to the rim of the valley, at most 334: the deeper the river cut into the land, the wider. */
float riverValley(RiverProfile river, float level) {
    return 1.6 * river.halfWidth + 6.0 + min(2.2 * abs(river.land - level), 270.0);
}

/** 0 .. 1: at the source the bed rises out of the water and the valley closes. */
float riverOpen(float halfWidth) { return smoothstep(0.3, 1.5, halfWidth); }

/** Bed and banks of a river of this level. */
float riverBed(RiverProfile river, float level) {
    float x = river.t / river.halfWidth;
    float depth = 1.5 + 0.07 * river.halfWidth;
    float h = river.t < river.halfWidth
                  ? level + 0.4 - depth * (1.0 - x * x)
                  : level + 0.4 + (river.land - level - 0.4) * smoothstep(river.halfWidth, riverValley(river, level), river.t);
    return mix(river.land, h, riverOpen(river.halfWidth));
}

#ifdef WATER_NET_BINDING
/**
 * The net of the streams around the camera (src/render/DrainageBuffer.hpp). x, y: first tile, z: tiles along a side; then the
 * places of the bins, the lists, the segments and the lakes.
 */
layout (std430, set = 0, binding = WATER_NET_BINDING) readonly buffer WaterNet { uvec4 waterNet[]; };

const float WATER_BIN = 512.0;
const int TILE_BINS = 48;
const float WATER_TILE = WATER_BIN * float(TILE_BINS);

/** A straight piece of a channel (ChannelSegment in src/terrain/Drainage.hpp). */
struct Segment {
    vec4 ends;
    vec2 level;
    vec2 halfWidth;
    vec2 lip;
    float upper;
    float lower;
    uint channel;
};

/** Number i of the lists of the bins. */
uint waterListed(uint i) { return waterNet[waterNet[1].y + (i >> 2)][i & 3u]; }

Segment waterSegment(uint number) {
    uint at = waterNet[1].z + 4u * number;
    vec4 a = uintBitsToFloat(waterNet[at + 1u]), b = uintBitsToFloat(waterNet[at + 2u]);
    return Segment(uintBitsToFloat(waterNet[at]), a.xy, a.zw, b.xy, b.z, b.w, waterNet[at + 3u].x);
}

/** What lies around a point: first channel, number of them, first lake, number of them. No water beyond the net. */
uvec4 waterNearby(vec2 xz) {
#ifdef WATER_NET_HIDDEN
    if (WATER_NET_HIDDEN) return uvec4(0u);
#endif
    ivec2 at = ivec2(floor(xz / WATER_BIN)) - ivec2(waterNet[0].xy) * TILE_BINS;
    int side = int(waterNet[0].z) * TILE_BINS;
    if (any(lessThan(at, ivec2(0))) || any(greaterThanEqual(at, ivec2(side)))) return uvec4(0u);
    return waterNet[waterNet[1].x + uint(at.y * side + at.x)];
}

/** The union of two basins, by the distance to their shores, with a round transition. */
float joinBasins(float x, float y) {
    float bend = max(0.3 - abs(x - y), 0.0);
    return min(x, y) - bend * bend / 1.2;
}

/**
 * 0 .. 1 in a lake, 1 on its shore, beyond it farther by 1 with every radius. Basins that run into each other in a row that
 * bends, with bays; the shore follows the ground h: it draws back from hills and reaches into hollows.
 */
float lakeShape(vec2 xz, vec4 lake, float h, uint seed) {
    vec2 p = (xz - lake.xy) / lake.z;
    uint dice = hashLattice(ivec3(floor(lake.x), 28, floor(lake.y)), seed + 184u);

    // the noise of every lake from another place
    vec2 from = 40.0 * vec2((float(dice & 63u) / 63.0), (float((dice >> 6) & 63u) / 63.0));
    vec2 wide = 1.4 * p + from, fine = 3.4 * p + from;
    p += 0.42 * vec2(gradientNoise(vec3(wide, 25.5), seed + 96u), gradientNoise(vec3(wide, 27.5), seed + 96u)) +
         0.20 * vec2(gradientNoise(vec3(fine, 26.5), seed + 97u), gradientNoise(vec3(fine, 28.5), seed + 97u));

    // the middle basin is long, one more lies at each of its ends
    float a = 6.2831853 * (float((dice >> 12) & 63u) / 63.0), b = a + 2.2 + 1.9 * (float((dice >> 18) & 63u) / 63.0);
    vec2 along = vec2(cos(a), sin(a)), other = vec2(cos(b), sin(b));
    float size = 0.18 + 0.22 * (float((dice >> 24) & 63u) / 63.0);
    float middle = length(vec2(dot(p, along) * 0.72, dot(p, vec2(-along.y, along.x)) * 1.15)) - 0.52;
    float first = distance(p, 0.68 * along) - size;
    float second = distance(p, 0.62 * other) - (0.52 - size);
    float shore = joinBasins(joinBasins(middle, first), second) + min(0.10, 14.0 / lake.z) * gradientNoise(vec3(xz / 45.0, 26.5), seed + 97u);
    return max(1.0 + shore + clamp((h - lake.w - 10.0) / 90.0, -0.12, 0.16), 0.0);
}

/** Basin and shore of a lake (centre, radius, level), carved into the ground h. */
float carveLake(vec2 xz, vec4 lake, float h, uint seed, inout InlandWater water) {
    float r = distance(xz, lake.xy) / lake.z;

    // open ground around the lake, for the cliffs and the relief of the zones
    water.reach = max(water.reach, 1.0 - smoothstep(1.3, 3.0, r));
    if (r >= 2.2) return h;
    r = lakeShape(xz, lake, h, seed);
    if (r >= 1.6) return h;
    if (r < 1.0) h = min(h, lake.w - (2.0 + lake.z * 0.035) * (1.0 - r * r) + 0.3 * smoothstep(0.8, 1.0, r));
    else {
        // the shore: a graded beach and a dam where the ground is lower than the water
        float beach = lake.w + 0.3 + (r - 1.0) * lake.z * 0.05;
        float upper = mix(lake.w + 0.3, h, smoothstep(1.0, 1.45, r));
        float lower = min(beach, h + 8.0) - smoothstep(1.3, 1.6, r) * 1000.0;
        h = max(min(h, upper), lower);
    }
    float weight = 1.0 - smoothstep(1.0, 1.3, r);
    if (weight > water.weight) {
        water.level = lake.w;
        water.weight = weight;
        water.kind = WATER_LAKE;
    }
    return h;
}

/** m by which the winding channels lie beside the straight pieces of the net. */
vec2 channelWarp(vec2 xz, uint seed) {
    return 14.0 * vec2(gradientNoise(vec3(xz / 120.0, 22.5), seed + 91u), gradientNoise(vec3(xz / 120.0, 23.5), seed + 92u));
}

/** The nearest point of a channel. */
struct ChannelPoint {
    // m to the centre line
    float t;
    float halfWidth;
    float level;

    // Segment
    float lip;
    float upper;
    float lower;

    // against the flow, unit length
    vec2 upstream;

    // m/s
    float speed;
};

const ChannelPoint NO_CHANNEL = ChannelPoint(1e9, 1.0, 0.0, 1e6, 0.0, 0.0, vec2(1.0, 0.0), 0.0);

/** m/s, of the water of a river that falls slope m per m. */
float riverSpeed(float slope) { return 0.3 + 14.0 * sqrt(max(slope, 0.0)); }

ChannelPoint nearestOn(Segment segment, vec2 xz, vec2 warp) {
    // from the start of the piece: far from the origin the sum of place and warp would be rounded
    vec2 at = (xz - segment.ends.xy) + warp;
    vec2 d = segment.ends.zw - segment.ends.xy;
    float square = max(dot(d, d), 1e-4);
    float u = clamp(dot(at, d) / square, 0.0, 1.0);
    return ChannelPoint(distance(at, u * d), mix(segment.halfWidth.x, segment.halfWidth.y, u),
                        mix(segment.level.x, segment.level.y, u), mix(segment.lip.x, segment.lip.y, u), segment.upper,
                        segment.lower, -d / sqrt(square), riverSpeed((segment.level.x - segment.level.y) / sqrt(square)));
}

/** The channels around a point, one after the other. */
struct ChannelSum {
    // m, the deepest cut
    float cut;

    // 0 .. 1, in the bed of a channel: the one farthest inside and the next one
    float inside;
    float insideNext;

    // m, the beds of these two against the land: the valley of a deeper channel does not cut them away
    float own;
    float ownNext;

    // m, the ground filled up under the first and its banks, and the highest bank of the others. No channel fills the bed of another
    float fill;
    float bank;

    // m, the bed under the water found so far
    float bed;

    // the water of the channel with the deepest bed
    float deepLevel;
    float deepWeight;
    Cliff deepFall;
};

/** Adds the bed of a channel to the sum; the one with the most water becomes water and fall (its low is not set). */
void addChannel(ChannelPoint at, float land, float shift, inout ChannelSum sum, inout InlandWater water, inout Cliff fall) {
    RiverProfile river = RiverProfile(land, at.halfWidth, at.t);
    float open = riverOpen(at.halfWidth);
    float rim = riverValley(river, at.level);

    // no other cliffs along the river: they would cut its valley
    water.reach = max(water.reach, open * (1.0 - smoothstep(rim, rim + 150.0, at.t)));
    if (at.t >= rim + 20.0) return;
    float surface = at.level, rise = 0.0, bed;
    float lip = at.lip + shift;
    if (abs(at.lip) < 40.0) {
        // the waterfall: a step of the bed, and the pool the water digs. Above or below the lip
        // by the level, not by the sign of lip: that is 0 at the end of both pieces that meet there
        bool above = at.level > 0.5 * (at.upper + at.lower);
        float upper = above ? at.level : at.upper, lower = above ? at.lower : at.level;
        float pool = (lip + 9.0) / 8.0;
        float dug = at.t < at.halfWidth ? 0.12 * (upper - lower) * exp(-pool * pool) * (1.0 - at.t / at.halfWidth) : 0.0;
        bed = riverBed(river, lower) - dug;
        rise = max(riverBed(river, upper) - bed, 0.0);
        bed += rise * smoothstep(-4.0, 4.0, lip);
        float fallen = clamp(-lip / fallReach(upper - lower), 0.0, 1.0);

        // beside the river nothing falls: below the lip there is only the lower water
        float beside = smoothstep(at.halfWidth, at.halfWidth + 3.0, at.t) * (1.0 - smoothstep(-4.0, 4.0, lip));
        surface = mix(upper, lower, max(fallen * fallen, beside));
    } else {
        bed = riverBed(river, at.level);
    }
    bool deepest = bed - land < sum.cut;
    sum.cut = min(sum.cut, bed - land);
    float own = open * (1.0 - smoothstep(at.halfWidth, 2.0 * at.halfWidth + 4.0, at.t)), filled = max(bed - land, 0.0);
    if (own > sum.inside) {
        sum.insideNext = sum.inside;
        sum.ownNext = sum.own;
        sum.bank = max(sum.bank, sum.fill);
        sum.inside = own;
        sum.own = bed - land;
        sum.fill = filled;
    } else {
        // two rivers as far inside: the lower bed
        if (own >= sum.insideNext) sum.ownNext = own > sum.insideNext ? bed - land : min(sum.ownNext, bed - land);
        sum.insideNext = max(sum.insideNext, own);
        sum.bank = max(sum.bank, filled);
    }

    // where the land is lower than the water only the bank holds it: no water behind that
    float edge = mix(at.halfWidth + 3.0, riverValley(river, surface), smoothstep(-0.5, 1.0, land - surface));
    float weight = open * (1.0 - smoothstep(at.halfWidth, edge, at.t)) * smoothstep(0.0, 1.5, land);
    Cliff ledge = Cliff(0.0, rise, false, true, 0.0, CliffLine(lip, 0.0, at.upstream));
    if (deepest) {
        sum.deepLevel = surface;
        sum.deepWeight = weight;
        sum.deepFall = ledge;
    }
    if (weight > water.weight) {
        water.level = surface;
        water.weight = weight;
        water.kind = WATER_RIVER;
        sum.bed = bed;
        fall = ledge;
    }
}

/** The streams, rivers and lakes of the net carved into the land. fall: rise > 0 at a waterfall. */
float carveWater(vec2 xz, float land, uint seed, out InlandWater water, out Cliff fall) {
    water = InlandWater(-1e9, 0.0, WATER_NONE, 0.0, vec2(0.0), 0.0);
    fall = NO_CLIFF;
    uvec4 nearby = waterNearby(xz);
    float h = land;
    [[dont_unroll]] for (uint i = 0u; i < nearby.w; ++i) {
        h = carveLake(xz, uintBitsToFloat(waterNet[waterNet[1].w + waterListed(nearby.z + i)]), h, seed, water);
    }
    if (nearby.y == 0u) return h;

    // no banks in a lake or in the sea: they would run through it as shoals
    float shore = (1.0 - water.weight) * smoothstep(0.0, 1.5, h);
    vec2 warp = channelWarp(xz, seed);
    float shift = lipShift(xz, seed);
    ChannelSum sum = ChannelSum(0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, h, 0.0, 0.0, NO_CLIFF);
    ChannelPoint nearest = NO_CHANNEL;
    uint channel = ~0u;

    // the mean of the pieces around: it turns gently from one to the next
    vec2 flow = vec2(0.0);
    float pieces = 0.0, lake = water.weight;
    [[dont_unroll]] for (uint i = 0u; i <= nearby.y; ++i) {
        // behind the last piece of a channel
        bool end = i == nearby.y;
        Segment segment = waterSegment(waterListed(nearby.x + min(i, nearby.y - 1u)));
        if ((end || segment.channel != channel) && nearest.t < 1e8) {
            addChannel(nearest, h, shift, sum, water, fall);
            nearest = NO_CHANNEL;
        }
        if (!end) {
            ChannelPoint here = nearestOn(segment, xz, warp);
            if (here.t < nearest.t) nearest = here;
            channel = segment.channel;
            float near = 1.0 / (1.0 + 0.01 * here.t * here.t);
            flow -= near * near * here.speed * here.upstream;
            pieces += near * near;
        }
    }
    water.flow = flow * ((1.0 - lake) / max(pieces, 1e-9));
    float low = min(sum.fill, sum.bank);
    float own = min(mix(sum.own, min(sum.own, sum.ownNext), sum.insideNext), 0.0);
    float cut = mix(sum.cut, max(sum.cut, own), sum.inside);
    float carved = h + cut + max(mix(sum.fill, low, sum.insideNext), mix(sum.bank, low, sum.inside)) * shore;

    // the valley of a deeper channel has cut the bed away: the water would hang in the air
    if (water.weight > 0.0 && sum.cut < 0.0 && carved < sum.bed - 2.0) {
        water.level = sum.deepLevel;
        water.weight = sum.deepWeight;
        water.kind = WATER_RIVER;
        fall = sum.deepFall;
    }
    return carved;
}
#endif // WATER_NET_BINDING

// distance (m, roughly) to a line that winds over scale metres: straight when seen from nearby. slice: which line
float longLineDistance(vec2 xz, float scale, float slice, uint seed) {
    return abs(fbm(vec3(xz / scale, slice), 2, seed)) * scale * 0.7;
}

/**
 * Underwater volcanoes of one size class, above the sea floor: at most one per square of cell metres, anywhere in it.
 * crowd: 0 .. 1, share of the squares that have one, tallest: height (m) of the highest. Few are large; they are
 * stretched and lobed, some have a crater and some a flat top.
 */
float seamountLayer(vec2 xz, float cell, float crowd, float tallest, uint seed) {
    float lobes = 1.0 + 0.7 * fbm(vec3(xz / (cell * 0.16), 7.5), 3, seed + 1u);

    // no foot is wider than half a square: only the four nearest squares reach here
    ivec2 first = ivec2(floor(xz / cell - 0.5));
    float highest = 0.0;
    [[dont_unroll]] for (int i = 0; i < 4; ++i) {
        ivec2 square = first + ivec2(i & 1, i >> 1);
        uint h = hashLattice(ivec3(square.x, 11, square.y), seed);
        uint k = hashLattice(ivec3(square.x, 12, square.y), seed);
        vec2 centre = (vec2(square) + vec2(float(h & 1023u), float((h >> 10) & 1023u)) / 1023.0) * cell;
        float chance = float((h >> 20) & 1023u) / 1023.0;
        float size = float(k & 1023u) / 1023.0;
        float angle = float((k >> 10) & 1023u) * 0.0030709;
        float stretch = 1.0 + 0.9 * float((k >> 20) & 63u) / 63.0;
        float top = 0.55 + 0.6 * float((k >> 26) & 63u) / 63.0;
        vec2 o = xz - centre;
        vec2 along = vec2(cos(angle), sin(angle));
        vec2 q = vec2(dot(o, along), (o.y * along.x - o.x * along.y) * stretch);
        float r = length(q) / (cell * (0.12 + 0.22 * size) * clamp(lobes, 0.45, 1.45));
        if (chance < crowd && r < 1.0) {
            // steeper toward the top, level at the foot
            float cone = (1.0 - r) * (1.0 - r) * (1.0 + 0.4 * r);
            float crater = top > 0.85 ? 0.08 * (1.0 - smoothstep(0.0, 0.09, r)) : 0.0;
            // lower where the crowd thins out: a volcano on that line is not cut in half
            float grown = smoothstep(0.0, 0.12, crowd - chance);
            highest = max(highest, grown * tallest * (0.12 + 0.88 * size * size * size) * (min(cone, top) - crater));
        }
    }
    return highest;
}

/** Height of the underwater volcanoes above the sea floor: in chains and swarms, few elsewhere; the highest are islands. */
float seamount(vec2 xz, uint seed) {
    float chain = 1.0 - smoothstep(20000.0, 110000.0, longLineDistance(xz, 900000.0, 11.5, seed + 48u));
    float swarm = smoothstep(0.12, 0.4, fbm(vec3(xz / 260000.0, 12.5), 2, seed + 49u));
    float crowd = max(chain, swarm);
    return max(seamountLayer(xz, 70000.0, 0.10 + 0.65 * crowd, 7000.0, seed + 100u),
               seamountLayer(xz, 19000.0, 0.09 + 0.6 * crowd, 1800.0, seed + 104u));
}

// Height of the deep sea floor: plains at 4.5 - 6 km, mid-ocean ridges (400 km wide, a rift along the crest) and trenches
// to MAX_OCEAN_DEPTH along lines of thousands of km, and volcanoes. inner: 0 at the foot of the continents
float oceanFloor(vec2 xz, float inner, uint seed) {
    float depth = 5200.0 + 1100.0 * fbm(vec3(xz / 400000.0, 7.5), 2, seed + 41u);
    float axis = longLineDistance(xz, 2600000.0, 9.5, seed + 45u);
    float swell = max(1.0 - axis / 200000.0, 0.0);
    float rift = max(1.0 - axis / 9000.0, 0.0);
    depth -= inner * (2400.0 * swell * swell - 1300.0 * rift);
    float groove = max(1.0 - longLineDistance(xz, 1700000.0, 8.5, seed + 42u) / 45000.0, 0.0);
    float open = smoothstep(-0.05, 0.1, fbm(vec3(xz / 1500000.0, 10.5), 2, seed + 46u));
    depth += (MAX_OCEAN_DEPTH - depth) * groove * sqrt(groove) * open * inner;
    return seamount(xz, seed) * (1.0 - groove) * inner - depth;
}

// m, side of the squares that hold one large volcano each at most
const float VOLCANO_CELL = 11000.0;

/** 0 .. 1 from some bits of a random number. */
float diceShare(uint dice, uint shift, uint mask) {
    return float((dice >> shift) & mask) / float(mask);
}

/** m from a point to the nearest lake that may lie around it, at most VOLCANO_CELL. */
float roomBesideLakes(vec2 xz, uint seed) {
    ivec2 own = ivec2(floor(xz / LAKE_CELL));
    float room = VOLCANO_CELL;
    [[dont_unroll]] for (int i = 0; i < 9; ++i) {
        vec2 lake;
        float radius;
        if (lakeInCell(own + ivec2(i % 3 - 1, i / 3 - 1), seed, lake, radius)) {
            room = min(room, distance(xz, lake) - 1.6 * radius);
        }
    }
    return room;
}

/** Middle and radius of the volcano of a square: the one of three random places that is farthest from the lakes. */
float volcanoPlace(ivec2 square, uint seed, out vec2 centre) {
    float widest = 1900.0 + 2300.0 * diceShare(hashLattice(ivec3(square.x, 29, square.y), seed + 180u), 0u, 255u);
    float room = -1.0;
    centre = vec2(1e9);
    [[dont_unroll]] for (int i = 0; i < 3; ++i) {
        uint h = hashLattice(ivec3(square.x, 32 + i, square.y), seed + 180u);
        vec2 place = (vec2(square) + vec2(diceShare(h, 0u, 1023u), diceShare(h, 10u, 1023u))) * VOLCANO_CELL;
        float beside = roomBesideLakes(place, seed) / 1.3;

        // far enough is enough: the first of those
        if (beside > room && room < widest) {
            room = beside;
            centre = place;
        }
    }
    return min(room, widest);
}

// what the crater of a large volcano holds
const uint CRATER_DRY = 0u;
const uint CRATER_LAKE = 1u;
const uint CRATER_LAVA = 2u;

// the lake or the lava fills the crater as far as CRATER_POND of the way to its rim, the ground is shaped up to CRATER_REACH
const float CRATER_POND = 0.62;
const float CRATER_REACH = 1.8;

// m from the lava at which the ground is as cold as elsewhere
const float LAVA_WARMTH = 75.0;

// the streams have cut through the rim: their bed falls this much per m from the lava in the crater until the flank is lower
const float CHANNEL_FALL = 0.05;

/** The large volcano at a point. */
struct Volcano {
    // m, a crater that holds something is left out: craterGround
    float relief;

    // 0 .. 1, where lava flows down the flank
    float lava;

    // 0 .. 1, how far that lava has cooled
    float cooled;

    // 0 .. 1, the notch of that lava in the rim: craterChannel
    float channel;

    // 0 .. 1, on and beside that lava
    float heat;

    // CRATER_DRY too where no crater is near
    uint kind;

    // way from the middle of the crater to its rim, 1: on the rim
    float share;

    // of the crater, m
    vec2 centre;
    float rim;
    float depth;
    float radius;
};

const Volcano NO_VOLCANO = Volcano(0.0, 0.0, 0.0, 0.0, 0.0, CRATER_DRY, 1e9, vec2(0.0), 0.0, 0.0, 1.0);

/**
 * 0 .. 1: the lava of an active volcano, one to four winding streams from the lava in the crater down the flank. side: direction
 * from the middle, away: m, r: share of the way to the foot, mouth: that of the rim, dice: of the volcano. bank: m, the walls
 * of cooled lava beside them; beside: 0 .. 1, no ravines there; cooled, channel, heat: of Volcano.
 */
float lavaStreams(vec2 side, float away, float r, float mouth, uint dice, inout float bank, inout float beside, inout float cooled, inout float channel, inout float heat) {
    const int count = 1 + int((dice >> 8) & 3u);
    float lava = 0.0;
    [[dont_unroll]] for (int j = 0; j < count; ++j) {
        uint h = hashLattice(ivec3(j, 36, int(dice >> 12)), dice);
        float slice = float(j) + 0.5;
        float bend = 0.55 * gradientNoise(vec3(2.3 * r, slice, 44.5), dice) + 0.09 * gradientNoise(vec3(11.0 * r, slice, 45.5), dice);
        float angle = 6.2831853 * diceShare(h, 0u, 1023u) + bend;
        vec2 way = vec2(cos(angle), sin(angle));
        float end = mouth + (1.0 - mouth) * (0.35 + 0.5 * diceShare(h, 10u, 255u));
        float run = smoothstep(mouth * 0.45, mouth * 0.58, r) * (1.0 - smoothstep(end - 0.12, end, r));
        float width = (9.0 + 20.0 * diceShare(h, 18u, 255u)) * (0.7 + r) * run;
        if (width > 2.0 && dot(side, way) > 0.0) {
            float x = abs(side.x * way.y - side.y * way.x) * away / width;
            float molten = 1.0 - smoothstep(0.75, 1.15, x);
            if (molten > lava) {
                // black toward its end, and along its edges sooner than in the middle
                float gone = clamp((r - mouth) / (end - mouth), 0.0, 1.0);
                lava = molten;
                cooled = min(smoothstep(0.30, 0.92, gone) + 0.5 * x * x * smoothstep(0.1, 0.6, gone), 1.0);
            }
            bank = max(bank, 0.13 * width * smoothstep(0.9, 1.5, x) * (1.0 - smoothstep(1.5, 3.2, x)));
            beside = max(beside, run * (1.0 - smoothstep(2.5, 6.0, x)));
            channel = max(channel, 1.0 - smoothstep(1.3, 4.0, x));

            // the black end is still warm
            float glow = 1.0 - 0.6 * smoothstep(0.3, 0.92, clamp((r - mouth) / (end - mouth), 0.0, 1.0));
            heat = max(heat, glow * min(2.0 * run, 1.0) * (1.0 - smoothstep(3.0, LAVA_WARMTH, (x - 1.0) * width)));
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
Volcano greatVolcano(vec2 xz, uint seed) {
    float crowd = clamp(0.75 + 0.6 * gradientNoise(vec3(xz / 34000.0, 40.5), seed + 180u), 0.5, 1.0);
    float uneven = 0.14 * gradientNoise(vec3(xz / 1100.0, 40.5), seed + 180u);

    // no foot is wider than half a square: only the four nearest squares reach here
    ivec2 first = ivec2(floor(xz / VOLCANO_CELL - 0.5));
    Volcano volcano = NO_VOLCANO;
    [[dont_unroll]] for (int i = 0; i < 4; ++i) {
        ivec2 square = first + ivec2(i & 1, i >> 1);
        uint h = hashLattice(ivec3(square.x, 14, square.y), seed + 180u);
        uint k = hashLattice(ivec3(square.x, 29, square.y), seed + 180u);
        uint t = hashLattice(ivec3(square.x, 31, square.y), seed + 180u);
        float chance = diceShare(h, 20u, 1023u);
        vec2 centre = vec2(1e9);
        float radius = chance < crowd ? volcanoPlace(square, seed, centre) : 0.0;
        vec2 o = xz - centre;
        float away = length(o);
        if (radius > 800.0 && away < 0.5 * VOLCANO_CELL) {
            float form = diceShare(k, 8u, 63u), wide = diceShare(k, 14u, 63u);

            // the direction of the long axis is also that of the fallen side
            float angle = 6.2831853 * diceShare(k, 20u, 63u), stretch = 1.0 + 0.8 * diceShare(k, 26u, 63u);
            vec2 along = vec2(cos(angle), sin(angle));
            vec2 q = vec2(dot(o, along), (o.y * along.x - o.x * along.y) * stretch);
            vec2 side = o / max(away, 1.0);
            float lobes = clamp(1.0 + 0.45 * gradientNoise(vec3(1.2 * side, 3.5), k) + uneven, 0.75, 1.3);
            float r = length(q) / (radius * lobes);
            if (r < 1.0) {
                float holds = diceShare(t, 0u, 255u);
                uint kind = crowd - chance < 0.075 ? CRATER_DRY : holds < 0.36 ? CRATER_LAVA : holds < 0.70 ? CRATER_LAKE : CRATER_DRY;
                float mouth = max(0.045 + 0.30 * wide * wide * wide, kind == CRATER_DRY ? 0.0 : 150.0 / radius);
                float bend = 0.45 + 0.45 * form;
                float cone = 1.0 - max(r, mouth);

                // m; a wide crater is a caldera with a level floor
                float height = (0.12 + 0.17 * form) * radius / sqrt(stretch);
                float depth = min(0.4 * mouth * radius / stretch, 0.35 * height);
                float fallen = kind != CRATER_DRY ? 0.0 : max(3.0 * diceShare(h, 8u, 15u) - 2.0, 0.0) * smoothstep(0.2, 0.9, dot(side, along)) *
                                     (1.0 - smoothstep(mouth, 3.5 * mouth, r));
                float crater = depth * max(1.0 - smoothstep(0.35 * mouth, mouth, r), fallen);
                float ravine = abs(gradientNoise(vec3(side * (3.0 + 4.5 * diceShare(h, 4u, 15u)), 41.5 + 3.0 * r), h));

                // the ravines end at the streams of lava
                float bank = 0.0, beside = 0.0, cooled = 0.0, channel = 0.0, heat = 0.0;
                float lava = kind == CRATER_LAVA ? lavaStreams(side, away, r, mouth, t, bank, beside, cooled, channel, heat) : 0.0;
                float flank = (1.0 - beside) * (0.10 + 0.32 * diceShare(h, 0u, 15u)) * (ravine - 0.2) * smoothstep(mouth, mouth + 0.3, r) * cone;

                // lower where the crowd thins out: a volcano on that line is not cut in half
                float grown = smoothstep(0.0, 0.15, crowd - chance);
                float whole = grown * (height * (cone * (1.0 - bend + bend * cone) + flank) + bank);
                float relief = kind == CRATER_DRY ? whole - grown * crater : whole;
                volcano.relief = max(volcano.relief, relief);
                if (kind != CRATER_DRY && r / mouth < volcano.share) {
                    volcano.kind = kind;
                    volcano.lava = lava * smoothstep(0.4, 0.6, grown);
                    volcano.cooled = cooled;
                    volcano.channel = channel;
                    volcano.heat = heat * smoothstep(0.4, 0.6, grown);
                    volcano.share = r / mouth;
                    volcano.centre = centre;
                    volcano.rim = grown * height * (1.0 - mouth) * (1.0 - bend * mouth);
                    volcano.depth = grown * depth;
                    volcano.radius = mouth * radius;
                }
            }
        }
    }
    return volcano;
}

/** Swarms of small cones of cinders, 30 - 250 m high, each with a random number of its own. */
float cinderConeRelief(vec2 xz, uint seed) {
    const float CELL = 2100.0;
    float swarm = 0.75 * smoothstep(-0.05, 0.4, gradientNoise(vec3(xz / 9000.0, 42.5), seed + 180u));
    if (swarm <= 0.0) return 0.0;
    float uneven = 1.0 + 0.3 * gradientNoise(vec3(xz / 600.0, 42.5), seed + 180u);
    ivec2 first = ivec2(floor(xz / CELL - 0.5));
    float highest = 0.0;
    [[dont_unroll]] for (int i = 0; i < 4; ++i) {
        ivec2 square = first + ivec2(i & 1, i >> 1);
        uint h = hashLattice(ivec3(square.x, 30, square.y), seed + 180u);
        vec2 centre = (vec2(square) + vec2(diceShare(h, 0u, 255u), diceShare(h, 8u, 255u))) * CELL;
        float chance = diceShare(h, 16u, 63u), size = diceShare(h, 22u, 31u), form = diceShare(h, 27u, 31u);
        float radius = 170.0 + 580.0 * size * size;
        float r = distance(xz, centre) * uneven / radius;
        if (chance < swarm && r < 1.0) {
            float mouth = 0.12 + 0.2 * form;
            float crater = 0.45 * mouth * (1.0 - smoothstep(0.0, mouth, r));
            float grown = smoothstep(0.0, 0.15, swarm - chance);
            highest = max(highest, grown * radius * (0.18 + 0.16 * form) * (1.0 - max(r, mouth) - crater));
        }
    }
    return highest;
}

/** Volcanoes of the volcanic zones; the small ones stand between and on the feet of the large ones. */
Volcano volcanoAt(vec2 xz, uint seed) {
    Volcano volcano = greatVolcano(xz, seed);
    volcano.relief += cinderConeRelief(xz, seed) * (1.0 - smoothstep(150.0, 600.0, volcano.relief)) * (1.0 - volcano.lava);
    return volcano;
}

// Dunes: winding crests across the wind, gentle on its side and steep in its lee, with small ones on their backs.
float duneRelief(vec2 xz, uint seed) {
    float along = 0.8 * xz.x + 0.6 * xz.y, across = 0.8 * xz.y - 0.6 * xz.x;
    float bend = 0.55 * gradientNoise(vec3(xz / 1900.0, 42.5), seed + 181u);
    float crest = 0.0;
    [[dont_unroll]] for (int i = 0; i < 2; ++i) {
        // moved downwind the more the higher it is
        float n = gradientNoise(vec3((along - 95.0 * crest) / 430.0 + bend, across / 1300.0, 43.5), seed + 181u);
        crest = max(1.0 - 1.8 * abs(n), 0.0);
        crest *= crest;
    }
    float size = 0.5 + 0.5 * smoothstep(-0.35, 0.35, gradientNoise(vec3(xz / 3700.0, 44.5), seed + 181u));
    float ripple = max(1.0 - 2.0 * abs(gradientNoise(vec3(along / 62.0, across / 170.0, 45.5), seed + 181u)), 0.0);
    return 72.0 * size * crest + 4.0 * ripple * ripple;
}

// Terraces: wide level steps of 22 m with short slopes between them.
float terraceRelief(vec2 xz, uint seed) {
    float n = 3.2 + 7.0 * fbm(vec3(xz / 3200.0, 46.5), 2, seed + 182u) + 0.16 * gradientNoise(vec3(xz / 240.0, 47.5), seed + 182u);
    float steps = max(n, 0.0);
    return 22.0 * (floor(steps) + smoothstep(0.70, 1.0, fract(steps)));
}

// Canyons: a high plain cut down to the old ground by winding gorges, three walls with benches between them.
float canyonRelief(vec2 xz, uint seed) {
    float n = abs(fbm(vec3(xz / 3600.0, 48.5), 3, seed + 183u) + 0.022 * gradientNoise(vec3(xz / 330.0, 49.5), seed + 183u));
    return 230.0 * (0.36 * smoothstep(0.034, 0.045, n) + 0.30 * smoothstep(0.070, 0.081, n) + 0.34 * smoothstep(0.118, 0.131, n));
}

// Karst: groups of limestone towers, 70 - 230 m high, with walls that stand almost upright.
float karstRelief(vec2 xz, uint seed) {
    const float CELL = 340.0;
    float crowd = smoothstep(-0.25, 0.1, gradientNoise(vec3(xz / 2300.0, 50.5), seed + 184u));
    vec2 lobes = vec2(gradientNoise(vec3(xz / 75.0, 51.5), seed + 184u), gradientNoise(vec3(xz / 75.0, 52.5), seed + 184u));
    vec2 place = xz + 26.0 * lobes;
    ivec2 own = ivec2(floor(place / CELL));
    float highest = 0.0;
    [[dont_unroll]] for (int i = 0; i < 9; ++i) {
        ivec2 cell = own + ivec2(i % 3 - 1, i / 3 - 1);
        uint h = hashLattice(ivec3(cell.x, 15, cell.y), seed + 184u);
        vec2 shift = vec2(float(h & 255u), float((h >> 8) & 255u)) / 255.0;
        float size = float((h >> 16) & 255u) / 255.0;
        float r = distance(place, (vec2(cell) + shift) * CELL) / (52.0 + 75.0 * size);
        bool stands = (h >> 24) < 170u;
        if (stands && r < 1.0) highest = max(highest, (70.0 + 160.0 * size) * (1.0 - 0.18 * r * r) * (1.0 - smoothstep(0.55, 1.0, r)));
    }
    return highest * crowd;
}

// The ground with the relief of its zone, but for the volcanoes. flatHeight: of the land there without any hills
float zoneRelief(vec2 xz, float height, float flatHeight, float reach, ZoneGround ground, uint seed) {
    // not on beaches, at rivers and lakes, high in the mountains; salt fills basins only
    float limit = ground.biome == BIOME_SALT_FLAT ? 300.0 : 1000.0;
    float share = ground.fade * (1.0 - reach) * smoothstep(4.0, 25.0, height) * (1.0 - smoothstep(limit, limit + 500.0, height - flatHeight));
    if (share <= 0.0) return height;
    switch (ground.biome) {
        case BIOME_DUNES: return height + share * duneRelief(xz, seed);
        case BIOME_TERRACE_STEPPE: return height + share * terraceRelief(xz, seed);
        case BIOME_CANYON: return height + share * canyonRelief(xz, seed);
        case BIOME_KARST: return height + share * karstRelief(xz, seed);
        case BIOME_SALT_FLAT: return mix(height, flatHeight, 0.985 * share);
        default: return height;
    }
}

// m to the neighbours that give the slope of the noise of a line: with less the rounding, which grows with the distance from
// the origin, would move the cliffs against those of the C++ side
const float LINE_STEP = 32.0;

/** canyon: two walls that face each other, 120 .. 240 m apart; else a single line. */
CliffLine cliffLine(vec2 xz, bool canyon, uint seed) {
    const float SCALE = 7000.0, E = LINE_STEP;
    float offset = canyon ? 34.5 : 33.5;

    // the point and two neighbours, a loop for the shader compiler: one copy of the noise
    vec3 at = vec3(0.0);
    [[dont_unroll]] for (int k = 0; k < 3; ++k) {
        at[k] = fbm(vec3((xz + vec2(k == 1 ? E : 0.0, k == 2 ? E : 0.0)) / SCALE, offset), 5, seed + 160u);
    }
    float n = at.x;
    vec2 g = (at.yz - n) / E;
    float steepness = max(length(g), 2e-5);
    if (!canyon) return CliffLine(n / steepness, n, g / steepness);
    float width = 90.0 + 60.0 * gradientNoise(vec3(xz / 900.0, 35.5), seed + 161u);
    return CliffLine(abs(n) / steepness - width, abs(n), g / (n < 0.0 ? -steepness : steepness));
}

// m between the middles of two provinces of the rock walls
const float WALL_PROVINCE = 42000.0;

/** Where the rock walls stand and which way: every province has a direction of its own. */
struct WallPlace {
    // > 0.1: walls of a kilometre stand here and there, and no other cliffs do; 0 between two provinces
    float region;

    // of the province: 32 random bits
    uint dice;
};

WallPlace wallPlace(vec2 xz, uint seed) {
    WallPlace place = WallPlace(gradientNoise(vec3(xz / 45000.0, 38.5), seed + 173u), 0u);
    if (place.region <= 0.0) return place;

    // the nearest middle and the next one
    ivec2 cell = ivec2(floor(xz / WALL_PROVINCE));
    float nearest = 1e9, next = 1e9;
    [[dont_unroll]] for (int k = 0; k < 9; ++k) {
        ivec2 c = cell + ivec2(k % 3 - 1, k / 3 - 1);
        uint h = hashLattice(ivec3(c.x, 18, c.y), seed + 185u);
        vec2 middle = (vec2(c) + 0.2 + 0.6 * vec2(float(h & 255u), float((h >> 8) & 255u)) / 255.0) * WALL_PROVINCE;
        float away = distance(xz, middle);
        next = min(next, max(nearest, away));
        if (away < nearest) {
            nearest = away;
            place.dice = h;
        }
    }
    place.region *= smoothstep(0.0, 5000.0, next - nearest);
    return place;
}

// m between two rock walls
const float WALL_SPACING = 17000.0;

/**
 * Grows by about 1 per WALL_SPACING in the direction turn, bent but never turning back: its whole numbers are lines that
 * cannot close, so that no wall runs around a tower.
 */
float wallCourse(vec2 xz, vec2 turn, uint seed) {
    float ahead = dot(xz, turn);
    return (ahead + 40000.0 * gradientNoise(vec3(xz / 130000.0, 39.5), seed + 174u)) / WALL_SPACING +
           0.30 * gradientNoise(vec3(xz / 14000.0, 46.5), seed + 174u) + 0.055 * gradientNoise(vec3(xz / 3600.0, 47.5), seed + 174u) +
           0.015 * gradientNoise(vec3(xz / 1100.0, 48.5), seed + 174u);
}

/** The nearest line of the walls: noise is the distance in WALL_SPACING, block: number of the raised land behind it. Some blocks rise
 * on the one side, some on the other. */
CliffLine wallLine(vec2 xz, uint dice, uint seed, out int block) {
    const float E = LINE_STEP;
    float angle = 6.2831853 * float((dice >> 16) & 255u) / 256.0;
    vec2 turn = vec2(cos(angle), sin(angle));

    // the point and two neighbours, a loop for the shader compiler: one copy of the noise
    vec3 at = vec3(0.0);
    [[dont_unroll]] for (int k = 0; k < 3; ++k) at[k] = wallCourse(xz + vec2(k == 1 ? E : 0.0, k == 2 ? E : 0.0), turn, seed);
    float n = at.x;
    vec2 g = (at.yz - n) / E;
    float steepness = max(length(g), 0.25 / WALL_SPACING);
    block = int(floor(n + 0.5));
    float side = (hashLattice(ivec3(block, 20, 3), seed + dice) & 1u) == 0u ? 1.0 : -1.0;
    float beyond = side * (n - float(block));
    return CliffLine(beyond / steepness, beyond, side * g / steepness);
}

/**
 * Rock walls of 0.5 .. 1.4 km: tilted blocks of land, steep on one side, falling back to the plain over 7 km. A wall has
 * WALL_STEPS steps with ledges between them. The steps stand farther apart than two CLIFF_REACH, so a point has to do with
 * the nearest one only, which is a cliff like any other. low: height without the wall, plain: continentLevel.
 */
Cliff rockWall(vec2 xz, float low, float plain, WallPlace place, uint seed) {
    Cliff cliff = NO_CLIFF;
    cliff.low = low;

    // nothing steep but the wall: every share changes over kilometres
    float share = smoothstep(0.10, 0.22, place.region) * smoothstep(100.0, 200.0, plain) * (1.0 - smoothstep(9000.0, 12000.0, low));
    if (share <= 0.0) return cliff;
    vec2 lake;
    float radius;
    if (lakeInCell(ivec2(floor(xz / LAKE_CELL)), seed, lake, radius)) {
        share *= smoothstep(1.6 * radius, 1.6 * radius + 2000.0, distance(xz, lake));
    }
    if (share <= 0.0) return cliff;
    int block;
    cliff.line = wallLine(xz, place.dice, seed, block);

    // some blocks lie flat
    uint h = hashLattice(ivec3(block, 19, 3), seed + place.dice);
    if ((h & 255u) < 90u) return cliff;
    float height = (950.0 + 600.0 * gradientNoise(vec3(xz / 7000.0, 40.5), seed + 175u)) * share *
                         (1.0 - smoothstep(0.05, 0.48, cliff.line.noise));
    if (height <= 0.0) return cliff;
    cliff.wall = height;

    // buttresses, corners and gullies
    float away = cliff.line.distance;
    if (abs(away) < 1500.0) {
        away += (90.0 * gradientNoise(vec3(xz / 330.0, 41.5), seed + 176u) + 30.0 * gradientNoise(vec3(xz / 95.0, 42.5), seed + 177u)) *
                    (1.0 - smoothstep(700.0, 1500.0, abs(away)));
    }

    // scree piled up against the wall, in cones
    float cones = 0.75 + 0.5 * gradientNoise(vec3(xz / 210.0, 43.5), seed + 178u);
    float scree = smoothstep(-0.36 * height, 10.0, away);
    cliff.low += 0.11 * height * cones * scree * scree;

    // the nearest step: the ledges climb and fall along the wall, run into each other, the scree or the top, and end there
    float split = gradientNoise(vec3(xz / 1700.0, 44.5), seed + 179u), ledge = gradientNoise(vec3(xz / 1300.0, 45.5), seed + 180u);
    float lowest = clamp(0.40 + 1.5 * split, 0.0, 1.0), middle = (1.0 - lowest) * clamp(0.5 + 1.6 * ledge, 0.0, 1.0);
    vec3 rises = vec3(lowest, middle, 1.0 - lowest - middle);
    vec3 starts = vec3(0.0, 78.0 + 34.0 * ledge, 160.0 + 34.0 * ledge + 34.0 * split);
    int nearest = 0;
    for (int k = 1; k < WALL_STEPS; ++k) {
        if (away > 0.5 * (starts[k - 1] + starts[k])) {
            nearest = k;
            cliff.low += rises[k - 1] * height;
        }
    }
    cliff.rise = rises[nearest] * height;
    cliff.line.distance = away - starts[nearest];
    return cliff;
}

/**
 * Cliffs along coasts, canyons in dry parts of the inland, walls in the mountains. low: height without them, region:
 * WallPlace.region.
 */
Cliff cliffAt(vec2 xz, float low, float mountain, float waterWeight, float region, uint seed) {
    Cliff cliff = NO_CLIFF;
    cliff.low = low;

    // no cliff between the two bands: they use different lines
    float coast = smoothstep(-30.0, -12.0, low) * (1.0 - smoothstep(45.0, 90.0, low));
    float inland = smoothstep(110.0, 180.0, low) * (1.0 - smoothstep(0.02, 0.10, region));
    if (coast + inland <= 0.0 || waterWeight >= 1.0) return cliff;
    float crowd = gradientNoise(vec3(xz / 11000.0, 36.5), seed + 162u);
    float share = coast * smoothstep(-0.15, 0.05, crowd) +
                        inland * smoothstep(0.12, 0.24, crowd + 0.25 * smoothstep(0.3, 0.6, mountain));
    if (share <= 0.0) return cliff;
    cliff.canyon = inland > 0.0;
    cliff.line = cliffLine(xz, cliff.canyon, seed);
    float height = 85.0 + 75.0 * gradientNoise(vec3(xz / 2600.0, 37.5), seed + 163u);

    // the raised land falls back to the plain gently
    cliff.rise = height * share * (1.0 - waterWeight) * (1.0 - smoothstep(0.08, 0.45, cliff.line.noise));
    return cliff;
}

/** The height at a cliff whose low is the ground at its foot. */
float cliffHeight(Cliff cliff) { return cliff.low + cliff.rise * smoothstep(-4.0, 4.0, cliff.line.distance); }

/** 0 .. 1: shallow sea around the continents, then the slope down to the deep sea floor. */
float shelfShare(Continent at) { return smoothstep(-0.1, 0.2, -at.ocean); }

/** A crater with a lake or lava. */
struct Crater {
    // Volcano::share, > CRATER_REACH: none near
    float share;

    // of the rim, m
    float radius;

    // m, of the water or the lava
    float level;
    bool lava;
};

const Crater NO_CRATER = Crater(1e9, 1.0, 0.0, false);

/** m, the water or the lava in the crater; far below the ground where the land around the volcano cannot hold it. */
float craterLevel(Volcano volcano, uint seed) {
    Continent at = continent(volcano.centre, seed);
    ZoneGround ground = zoneGround(volcano.centre, seed);
    float mountain, level;
    float land = rawLand(volcano.centre, at, seed, mountain, level);
    float share = ground.biome == BIOME_VOLCANIC ? ground.fade * smoothstep(4.0, 25.0, land) : 0.0;

    // lava stands higher than a lake: it runs over
    float below = (volcano.kind == CRATER_LAVA ? 0.35 : 0.6) * share * volcano.depth;
    float filled = mix(land + at.plateau + share * volcano.rim, -220.0, shelfShare(at)) - below;
    return share > 0.5 && filled > 16.0 ? filled : -1e9;
}

/** The ground in and around a crater: a level floor or the bed of the lake, walls, and a rim that is nowhere too low. */
float craterGround(Crater crater, float height) {
    float s = crater.share;
    if (s >= CRATER_REACH) return height;
    if (s < CRATER_POND) {
        float deep = s / CRATER_POND;
        return crater.level - (crater.lava ? 0.0 : (2.0 + 0.12 * crater.radius) * (1.0 - deep * deep));
    }
    float beach = crater.level + 0.25 * (s - CRATER_POND) * crater.radius;
    float dam = crater.level + 6.0 - 0.6 * max(s - 1.0, 0.0) * crater.radius - 1000.0 * smoothstep(1.4, CRATER_REACH, s);
    return max(mix(min(beach, height), height, smoothstep(CRATER_POND, 1.0, s)), min(beach, dam));
}

/** The ground with the notch that a stream of lava has cut into the rim. channel: Volcano.channel. */
float craterChannel(Crater crater, float channel, float height) {
    float cut = channel * (1.0 - smoothstep(2.5, 4.0, crater.share));
    float bed = crater.level - CHANNEL_FALL * max(crater.share - CRATER_POND, 0.0) * crater.radius;
    return min(height, mix(height, bed, cut));
}

/** The land before the water runs over it. */
struct DryLand {
    float height;

    // continentLevel
    float level;

    // WallPlace.region
    float region;
    float mountain;
    ZoneGround ground;

    // the rock wall, which the height has already
    Cliff wall;
    Crater crater;

    // Volcano.lava, .cooled, .heat
    float lava;
    float cooled;
    float heat;
};

/** With the rock walls, the volcanoes and the slope into the sea (shelfShare), without the other cliffs and the relief of the zones. */
DryLand dryLand(vec2 xz, Continent at, uint seed) {
    DryLand land;
    float height = rawLand(xz, at, seed, land.mountain, land.level);
    float channel = 0.0;
    land.ground = NO_ZONE;
    land.crater = NO_CRATER;
    land.lava = 0.0;
    land.cooled = 0.0;
    land.heat = 0.0;
    if (height > -31.0) {
        land.ground = zoneGround(xz, seed);
        if (land.ground.biome == BIOME_VOLCANIC && land.ground.fade > 0.0) {
            float share = land.ground.fade * smoothstep(4.0, 25.0, height);
            Volcano volcano = volcanoAt(xz, seed);
            height += share * volcano.relief;
            if (volcano.kind != CRATER_DRY && (volcano.share < CRATER_REACH || max(volcano.channel, volcano.heat) > 0.0)) {
                float level = craterLevel(volcano, seed);
                if (level > 0.0) {
                    land.crater = Crater(volcano.share, volcano.radius, level, volcano.kind == CRATER_LAVA);
                    land.lava = volcano.lava * smoothstep(0.4, 0.6, land.ground.fade);
                    land.cooled = volcano.cooled;
                    land.heat = volcano.heat * smoothstep(0.4, 0.6, land.ground.fade);
                    channel = volcano.channel;
                } else height -= share * volcano.depth * (1.0 - smoothstep(0.35, 1.0, volcano.share));
            }
        }
    }
    height += at.plateau;
    WallPlace place = wallPlace(xz, seed);
    land.region = place.region;
    land.wall = rockWall(xz, height, land.level, place, seed);
    land.wall.rise *= smoothstep(1.2, CRATER_REACH, land.crater.share);
    land.height = craterGround(land.crater, mix(cliffHeight(land.wall), -220.0, shelfShare(at)));
    if (channel > 0.0) land.height = craterChannel(land.crater, channel, land.height);
    return land;
}

/** Water or lava in the crater and the lava on the flanks; no river runs into a crater. fall: the waterfall of carveWater. */
void fillCrater(DryLand land, inout float height, inout InlandWater water, inout Cliff fall) {
    float s = land.crater.share;
    float lava = land.lava * (1.0 - water.weight);

    // the rivers quench it
    float cooled = max(land.cooled, smoothstep(0.2, 0.8, water.reach));
    if (s < CRATER_REACH) {
        height = mix(land.height, height, smoothstep(1.4, CRATER_REACH, s));
        water = InlandWater(-1e9, 0.0, WATER_NONE, 0.0, vec2(0.0), 0.0);
        water.reach = 1.0 - smoothstep(1.4, CRATER_REACH, s);
        fall = NO_CLIFF;
        if (land.crater.lava) {
            lava = max(lava, 1.0 - smoothstep(CRATER_POND, CRATER_POND + 0.05, s));
            water.heat = 1.0 - smoothstep(0.8, 1.6, s);
        } else if (s < 0.85) {
            water.kind = WATER_CRATER;
            water.level = land.crater.level;
            water.weight = 1.0 - smoothstep(0.72, 0.85, s);
        }
    }
    water.heat = max(water.heat, land.heat);
    if (lava > 0.0) {
        water.kind = WATER_LAVA;
        water.level = height;
        water.weight = lava;
        water.flow = vec2(s < 1.0 ? land.cooled : cooled, 0.0);
    }
}

/** Lava lies on the finished ground, and the sea quenches it. */
void settleLava(inout InlandWater water, float height) {
    if (water.kind != WATER_LAVA) return;
    water.level = height;
    water.flow.x = max(water.flow.x, 1.0 - smoothstep(2.0, 14.0, height));
}

#ifdef WATER_NET_BINDING
/** Height of the terrain without its 3D noise. cliff: for the wall, which the height only has as a steep ramp. */
float baseHeightWater(vec2 xz, uint seed, out float mountain, out InlandWater water, out Cliff cliff, out ZoneGround ground) {
    Continent at = continent(xz, seed);
    DryLand land = dryLand(xz, at, seed);
    mountain = land.mountain;
    ground = land.ground;

    float shelf = shelfShare(at);
    float deep = shelf * at.deep;
    float seaFloor = deep > 0.0 ? oceanFloor(xz, smoothstep(0.6, 1.0, deep), seed) : 0.0;

    // the water lies on the real ground, so no river runs on over the sea; the sea takes the same share of the cut below
    float real = mix(land.height, seaFloor, deep);
    float height = land.height + (carveWater(xz, real, seed, water, cliff) - real) / max(1.0 - deep, 0.5);
    fillCrater(land, height, water, cliff);
    if (ground.fade > 0.0) {
        height = zoneRelief(xz, height, mix(steepenShore(land.level + plateauSwell(xz, at.plateau, seed)) + at.plateau, -220.0, shelf), water.reach, ground, seed);
    }
    if (shelf > 0.0) {
        mountain *= 1.0 - shelf;
        height = mix(height, seaFloor, deep);
    }
    if (cliff.rise > 0.0 || (land.wall.wall > 0.0 && shelf <= 0.0)) {
        // a waterfall or a rock wall: the height has the step already
        if (cliff.rise <= 0.0) cliff = land.wall;
        cliff.low = 0.0;
        cliff.low = height - cliffHeight(cliff);
        settleLava(water, height);
        return height;
    }

    // lava digs no valley, it falls down the cliffs
    bool dry = water.kind == WATER_NONE || water.kind == WATER_LAVA;
    cliff = cliffAt(xz, height, mountain, max(water.reach, dry ? 0.0 : water.weight), land.region, seed);

    // no rock stands in the sand and the salt
    cliff.rise *= 1.0 - ground.calm;
    height = cliffHeight(cliff);
    settleLava(water, height);
    return height;
}
#endif // WATER_NET_BINDING

/**
 * How far (m) the wall stands out at p: hard beds and lumps lean over the softer rock between them, the foot is
 * undercut.
 */
float cliffBulge(Cliff cliff, vec3 p, uint seed) {
    if (cliff.wall > 0.0) {
        // slabs and pillars far taller than wide that meet in sharp corners; the lattice leans, or its rows would show
        vec3 q = {p.x + 0.23 * p.y, p.y + 0.31 * p.x - 0.27 * p.z, p.z - 0.19 * p.y};
        float corners = abs(gradientNoise(vec3(q.x / 88.0, q.y / 390.0, q.z / 88.0), seed + 164u));
        float pillars = abs(gradientNoise(vec3(q.x / 31.0, q.y / 150.0, q.z / 31.0), seed + 164u));

        // roofs: here and there the wall leans out more and more upwards and then steps back
        float place = gradientNoise(q / 230.0, seed + 165u);
        float lean = fract(q.y / 130.0 + 2.2 * place);
        float roofs = 17.0 * smoothstep(-0.05, 0.2, place) * (lean - smoothstep(0.9, 1.0, lean));
        float bulge = 13.0 - 52.0 * corners - 17.0 * pillars + roofs;
        return clamp(bulge, 4.0 - CLIFF_REACH, CLIFF_REACH - 4.0) * smoothstep(8.0, 45.0, cliff.rise);
    }
    float lumps = 17.0 * gradientNoise(vec3(p.x / 55.0, p.y / 24.0, p.z / 55.0), seed + 164u);
    float bed = fract(p.y / 17.0 + 0.9 * gradientNoise(p / 90.0, seed + 165u));
    float ledges = 5.0 * (smoothstep(0.1, 0.35, bed) - smoothstep(0.75, 1.0, bed) - 0.55);
    float foot = (p.y - cliff.low - 4.0) / 6.0;
    float bulge = (lumps + ledges - 6.0 * exp(-foot * foot)) * smoothstep(8.0, 45.0, cliff.rise);

    // behind the falling water
    return cliff.fall ? clamp(bulge, -6.0, -1.0) : bulge;
}

const float MOUTH_CELL = 1100.0;

// m from the wall to the hall at the end, and how much lower its floor lies
const float MOUTH_LENGTH = 150.0;
const float MOUTH_DROP = 46.0;

/** Cave entrance at the foot of a cliff, seen from a column. */
struct CaveMouth {
    // m from the entrance into the rock and across, on the winding way; along is far below 0 without an entrance
    float along;
    float across;

    // 0 .. 1, closes the ones below low cliffs and at the sea
    float open;
};

/** Entrance of a cell of MOUTH_CELL: a point on the line of the cliffs near a random point; false without one within 450 m. */
bool mouthInCell(ivec2 cell, bool canyon, uint seed, out vec2 entrance, out vec2 inward) {
    uint h = hashLattice(ivec3(cell.x, 17, cell.y), seed + 166u);
    vec2 start = (vec2(cell) + 0.2 + 0.6 * vec2(float(h & 255u), float((h >> 8) & 255u)) / 255.0) *
                            MOUTH_CELL;
    entrance = start;
    float left = 1e9;
    for (int i = 0; i < 5; ++i) {
        CliffLine line = cliffLine(entrance, canyon, seed);
        left = line.distance;
        inward = line.inward;

        // no cliff near this cell
        if (i == 0 && abs(left) > 700.0) return false;
        entrance -= inward * clamp(left, -250.0, 250.0);
    }
    return abs(left) < 0.5 && distance(entrance, start) < 450.0;
}

CaveMouth caveMouth(vec2 xz, Cliff cliff, uint seed) {
    CaveMouth mouth = CaveMouth(-1e9, 0.0, 0.0);
    if (cliff.fall || cliff.wall > 0.0 || cliff.rise < 12.0 || cliff.low < 1.0 || cliff.line.distance < -40.0 || cliff.line.distance > 280.0) return mouth;
    ivec2 cell = ivec2(floor(xz / MOUTH_CELL));
    float nearest = 300.0;
    for (int k = 0; k < 9; ++k) {
        vec2 entrance, inward;
        ivec2 other = cell + ivec2(k % 3 - 1, k / 3 - 1);

        // the start lies in the middle 60 % of its cell
        vec2 lo = (vec2(other) + 0.2) * MOUTH_CELL - 750.0, hi = (vec2(other) + 0.8) * MOUTH_CELL + 750.0;
        bool inside = xz.x > lo.x && xz.y > lo.y && xz.x < hi.x && xz.y < hi.y;
        if (inside && mouthInCell(other, cliff.canyon, seed, entrance, inward)) {
            vec2 q = xz - entrance;
            float along = dot(q, inward);
            float apart = length(q - inward * clamp(along, 0.0, MOUTH_LENGTH));
            if (apart < nearest) {
                nearest = apart;
                mouth.along = along;
                mouth.across = dot(q, vec2(-inward.y, inward.x));
            }
        }
    }
    mouth.across += 22.0 * gradientNoise(vec3(mouth.along / 70.0, 0.5, 0.5), seed + 167u) *
                    smoothstep(5.0, 60.0, mouth.along);
    mouth.open = smoothstep(12.0, 32.0, cliff.rise) * smoothstep(1.0, 3.0, cliff.low);
    return mouth;
}

/** The way in: open below 0. A wide mouth, a winding passage down with a level floor, a hall where the caves begin. */
float mouthDensity(CaveMouth mouth, Cliff cliff, vec3 p, uint seed) {
    if (mouth.open <= 0.0 || mouth.along < -30.0 || mouth.along > MOUTH_LENGTH + 40.0 || abs(mouth.across) > 50.0) return 1000.0;
    float down = clamp((mouth.along - 12.0) / (MOUTH_LENGTH - 12.0), 0.0, 1.0);
    float hall = smoothstep(MOUTH_LENGTH - 45.0, MOUTH_LENGTH, mouth.along);
    float radius = (mix(9.5, 5.5, smoothstep(0.0, 55.0, mouth.along)) + 9.0 * hall) * mouth.open;
    float level = cliff.low + 0.5 - MOUTH_DROP * down;
    float beyond = max(mouth.along - MOUTH_LENGTH, max(-16.0 - mouth.along, 0.0));

    // the walls hardly bulge in: the way stays open
    float rough = min(3.2 * gradientNoise(p / 11.0, seed + 168u) + 5.0 * gradientNoise(p / 30.0, seed + 169u), 1.2);
    float tube = length(vec3(mouth.across, (p.y - level - radius * 0.45) * 1.15, beyond)) - radius + rough;
    return max(tube, level + 0.12 * rough - p.y) * 0.45;
}

#ifdef WATER_NET_BINDING
float baseHeightWater(vec2 xz, uint seed, out float mountain, out InlandWater water) {
    Cliff cliff;
    ZoneGround ground;
    return baseHeightWater(xz, seed, mountain, water, cliff, ground);
}

float baseHeight(vec2 xz, uint seed, out float mountain) {
    InlandWater water;
    return baseHeightWater(xz, seed, mountain, water);
}
#endif // WATER_NET_BINDING

// Only LOD 0 (2 m voxels, within ~256 m of the camera) keeps the caves: coarser voxels alias the 26-38 m caves into noise
// blobs and spend most of the triangle budget on them.
float caveWeightForVoxel(float voxel) {
    return 1.0 - smoothstep(2.0, 4.0, voxel);
}

// The cenote pits are wide enough (17 m and more) for LOD 2. That reaches 768 m, farther than the deepest pit (500 m):
// from its bottom the sky is always seen.
bool pitsForVoxel(float voxel) { return voxel < 16.0; }

// World floor (design: 15 km down, mirrored by Constants in TerrainLayout.hpp). A cavern spans the last few hundred
// metres: its ceiling hangs from MANTLE_CEILING, the lava sea (rendered as a plane) covers its floor.
const float MANTLE_LAVA_LEVEL = -15000.0;
const float MANTLE_FLOOR = -15060.0;
const float MANTLE_CEILING = -14700.0;

float mantleCeiling(vec2 xz, uint seed) {
    float broad = fbm(vec3(xz / 1800.0, 3.5), 3, seed + 30u) * 110.0;
    float ridge = 1.0 - abs(gradientNoise(vec3(xz / 140.0, 4.5), seed + 31u));
    ridge *= ridge;
    ridge *= ridge * ridge; // ^6: hanging ridges and near-pillars
    return MANTLE_CEILING + broad - ridge * 170.0;
}

// cenote pit under a doline: irregular walls, ledges, closing at its bottom; < 0 inside
/** 0 .. 1, how wide the pits are open: closed under rivers and lakes, whose water would hang over them. reach: InlandWater. */
float pitOpening(float reach) { return 1.0 - smoothstep(0.7, 0.95, reach); }

/** h: height of the column, reach: of its InlandWater. */
float pitDensity(vec3 p, float h, float reach, uint seed) {
    Doline dl;
    if (!dolineAt(p.xz, seed, dl) || dl.pitDepth <= 0.0) {
        return 1000.0;
    }

    // ~ height before the bowl (mask edges are soft anyway)
    float mask = karstMask(p.xz, h + dl.depth, seed) * pitOpening(reach);
    float z = h - p.y;
    vec2 q = dolineOffset(p.xz, dl.centre, seed) +
             vec2(gradientNoise(p / 10.0, seed + 54u), gradientNoise(p / 10.0 + vec3(5.2, 1.3, 7.7), seed + 54u)) * 4.0;
    float ledges = smoothstep(0.6, 1.0, fract(z / 22.0)) * 0.25;
    float radius = dl.radius * 0.35 * (0.8 + ledges + 0.15 * gradientNoise(vec3(p.xz / 9.0, p.y / 14.0), seed + 53u));
    radius *= mask * (1.0 - smoothstep(dl.pitDepth * 0.7, dl.pitDepth, z));
    return (length(q) - radius) * 0.45;
}

// fault fissures: tilted (60-90 degree dip) sheet-like slots, 3-8 m wide, coherent over ~1 km of depth
float fissureDensity(vec3 p, uint seed) {
    float zone = smoothstep(0.1, 0.35, gradientNoise(p / 1500.0, seed + 60u));
    if (zone <= 0.0) {
        return 1000.0;
    }
    vec2 tilt = vec2(gradientNoise(vec3(p.xz / 4000.0, 12.5), seed + 61u),
                     gradientNoise(vec3(p.xz / 4000.0, 13.5), seed + 61u)) * 0.9;
    vec3 q = vec3(p.x + p.y * tilt.x, p.y, p.z + p.y * tilt.y);
    float n = gradientNoise(vec3(q.x / 260.0, q.y / 1100.0, q.z / 260.0), seed + 62u);
    float width = (0.006 + 0.010 * (gradientNoise(p / 90.0, seed + 63u) * 0.5 + 0.5)) * zone;
    float open = smoothstep(-0.2, 0.15, gradientNoise(vec3(q.x / 150.0, q.y / 220.0, q.z / 150.0), seed + 64u));
    return (abs(n) - width * open) * 260.0 * 0.45;
}

/**
 * Squeezes: straight joints in the rock, 0.5 to 0.9 m wide, 4 to 8 m high and up to 70 m long, that a person just fits
 * through. The grid of the mesh is wider than they are. They survive because the middle of each lies on lattice points of
 * every level that has caves (even metres, along an axis or a diagonal): these are open, their neighbours are rock, and
 * the walls between them come out exactly as wide as here.
 */
float squeezeDensity(vec3 p, uint seed) {
    const vec3 CELL = vec3(96.0, 40.0, 96.0);
    float d = 1000.0;
    for (int layer = 0; layer < 2; ++layer) {
        vec3 shift = float(layer) * 0.5 * CELL;
        ivec3 cell = ivec3(floor((p + shift) / CELL));
        uint h = hashLattice(cell, seed + 190u + uint(layer));
        vec3 middle = (vec3(cell) + 0.5) * CELL - shift + 2.0 * vec3(ivec3((h >> 4) % 13u, (h >> 8) % 15u, (h >> 12) % 13u) - ivec3(6, 7, 6));
        vec3 q = p - middle;
        uint course = (h >> 2) & 3u;
        vec2 way = course == 0u ? q.xz : (course == 1u ? q.zx : vec2(q.x + (course == 2u ? q.z : -q.z), q.x + (course == 2u ? -q.z : q.z)) * 0.70710678);
        float reach = 22.0 + 14.0 * float((h >> 16) & 255u) / 255.0;
        float rise = 2.2 + 1.8 * float(h >> 24) / 255.0;
        if ((h & 3u) != 0u && abs(way.y) < reach + 4.0 && abs(q.y) < rise + 4.0) {
            // closing toward its ends and to a crack at the top
            float halfWidth = 0.35 + 0.2 * gradientNoise(p / 4.0, seed + 192u) - 0.08 * max(abs(way.y) - reach + 4.0, 0.0) - 0.2 * max(q.y - rise + 1.5, 0.0);
            d = min(d, max((abs(way.x) - halfWidth) * 0.5, (-rise - q.y) * 0.5));
        }
    }
    return d;
}

// lava tubes below ~8 km: flattened, gently inclined tunnels (spaghetti in a vertically squashed domain)
float lavaTubeDensity(vec3 p, uint seed) {
    // ~20% of the deep rock holds tube systems
    float g = smoothstep(7500.0, 9000.0, -p.y) * smoothstep(0.2, 0.35, gradientNoise(p / 900.0, seed + 72u));
    if (g <= 0.0) {
        return 1000.0;
    }
    vec3 q = vec3(p.x / 220.0, p.y / 70.0, p.z / 220.0);
    float n1 = gradientNoise(q, seed + 70u);
    float n2 = gradientNoise(q + vec3(31.7, -5.3, 11.1), seed + 71u);
    return (abs(n1) + abs(n2) - 0.045 * g) * 70.0 * 0.45;
}

// 3D noise part of the density: moves the surface up to +-31 m away from the base height
float terrainNoise(vec3 p, float mountain, float waterWeight, float swamp, float calm, uint seed) {
    // flatter in swamps and on river / lake beds and shores (the water level must meet the ground cleanly)
    float noise = fbm(p / 35.0, 3, seed + 4u) * (1.2 + mountain * 1.2) * mix(1.0, 0.14, max(swamp, calm)) *
                  mix(1.0, 0.3, waterWeight);
    if (swamp > 0.0) noise += swamp * gradientNoise(p / 6.0, seed + 5u) * 0.07; // hummocks ~0.6 m
    return noise;
}

/**
 * Distance (m) to the nearest line where two noises are both 0, a = gradientNoiseSlope of the one, b = of the other,
 * scale: m per lattice cell. First order, exact near the line: passages around it keep their width, |a| + |b| makes
 * sheets where the noises change slowly and threads thinner than the grid where they change fast.
 */
float lineDistance(vec4 a, vec4 b, float scale) {
    // the shortest step to both zeros at once, by the inverse of the 2 x 2 matrix of the products of the gradients
    float aa = dot(a.xyz, a.xyz) + 0.02, bb = dot(b.xyz, b.xyz) + 0.02, ab = dot(a.xyz, b.xyz);
    return scale * sqrt(max((a.w * a.w * bb - 2.0 * a.w * b.w * ab + b.w * b.w * aa) / (aa * bb - ab * ab), 0.0));
}

/**
 * Rooms and passages of the noise caves: open below 0. offset moves the walls by about that many metres (> 0: more
 * rock); the two fields have different slopes, so each gets its own factor. w: radius of the passages (m), none gets
 * thinner than MIN_PASSAGE: the grid of 1 to 2 m would tear it into pieces.
 * Cave coordinates are scaled by reciprocals: GPUs round divisions differently, and these terms amplify it.
 */
float caveCore(vec3 q, float w, float roomThreshold, float offset, uint seed) {
    float room = (roomThreshold - gradientNoise(q * (1.0 / 95.0), seed + 10u)) * 12.5 + offset * 0.16;
    const float SCALE = 60.0, MIN_PASSAGE = 2.8;
    vec4 s1 = gradientNoiseSlope(q * (1.0 / SCALE), seed + 11u);
    vec4 s2 = gradientNoiseSlope(q * (1.0 / SCALE) + vec3(17.3, 5.1, -9.7), seed + 12u);
    float passage = (lineDistance(s1, s2, SCALE) - max(w - offset, MIN_PASSAGE)) * 0.5;

    // rounded where a passage meets a room: no blades of rock between them
    float k = max(0.5 - abs(room - passage), 0.0);

    // no deeper: the sealed ground below the surface and the sea has to hold above the largest rooms
    return max(min(room, passage) - 0.5 * k * k, -1.8);
}

/**
 * Vast halls, wider than high: open below 0. vast: 0 .. 1, how far inside of a zone of halls; offset as in caveCore.
 * They close toward the surface (none above ~27 m of depth): only the cenotes open to the sky.
 */
float caveHall(vec3 q, float vast, float depth, float offset, uint seed) {
    float noise = gradientNoise(q * vec3(1.0, 1.5, 1.0) * (1.0 / 150.0), seed + 130u);
    return (0.60 - 0.34 * vast - noise) * 18.0 + offset * 0.16 + max(0.0, 80.0 - depth) * 0.25;
}

/**
 * Noise caves (CAVE_DESIGN.md): winding passages of changing width, ledges along the rock beds, rough walls (only what
 * the 2 m grid can hold, finer relief is shaded) and floors levelled by sediment. Zones of ~600 m differ in size:
 * tight passages, rooms and passages, vast halls (TERRAIN_SHAPE_DESIGN.md).
 */
float caveShape(vec3 p, float depth, uint seed) {
    vec3 q = p + 12.0 * vec3(gradientNoise(p * (1.0 / 45.0), seed + 120u), 0.5 * gradientNoise(p * (1.0 / 45.0), seed + 121u),
                             gradientNoise(p * (1.0 / 45.0), seed + 122u));
    float zone = gradientNoise(p * (1.0 / 600.0), seed + 129u);
    float narrow = 1.0 - smoothstep(-0.2, 0.0, zone);
    float w = (3.5 + 5.5 * smoothstep(-0.35, 0.45, gradientNoise(p * (1.0 / 90.0), seed + 123u))) * (1.0 - 0.35 * narrow);
    float roomThreshold = 0.36 + 0.14 * narrow + 0.12 * smoothstep(500.0, 9000.0, depth); // rooms widen with depth
    // beds of ~11 m, wavy, missing in places: hard ones stand out of the wall
    float bed = fract(p.y * (1.0 / 11.0) + 1.6 * gradientNoise(p * (1.0 / 60.0), seed + 124u));
    float ledges = (smoothstep(0.1, 0.4, bed) - smoothstep(0.8, 1.0, bed) - 0.6) * 1.6 *
                   smoothstep(-0.3, 0.3, gradientNoise(p * (1.0 / 75.0), seed + 126u));
    float crags = (0.4 - 2.0 * abs(gradientNoise(p * (1.0 / 9.0), seed + 125u))) * 1.8;
    float d = caveCore(q, w, roomThreshold, ledges + crags, seed);
    // sediment: a gently rolling plane every 16 m, filled up to where the cave bottom lies less than FILL below it
    const float SPACING = 16.0, FILL = 6.0;
    float lift = 2.5 * gradientNoise(vec3(p.x * (1.0 / 40.0), 0.5, p.z * (1.0 / 40.0)), seed + 127u);
    float plane = ceil((p.y - lift - 2.0) / SPACING) * SPACING + lift;

    // -2 .. 14 m
    float under = plane - p.y;

    // the same slope on both sides of the surface, or the mesh would snap it to the grid. Steep from 1.5 m outside of the
    // layer on: below any cave value where the plane changes, so the density stays continuous
    float fill = min(under, FILL + 1.0 - under);
    float layer = min(fill * 0.55, fill * 12.0 + 17.0);
    if (layer > d) {
        float bottom = caveCore(q + vec3(0.0, under - FILL, 0.0), w, roomThreshold, 0.0, seed);
        d = max(d, min(layer, bottom * 1.5));
    }
    // after the sediment: its layers would fill the halls
    float vast = smoothstep(0.05, 0.25, zone);
    if (vast > 0.0) d = min(d, caveHall(q, vast, depth, ledges + crags, seed));
    return d;
}

/** Moisture of the cave rock: 0 dry .. 1 wet. */
float caveWetness(vec3 p, uint seed) {
    return smoothstep(-0.25, 0.35, gradientNoise(p / 60.0, seed + 128u));
}

/**
 * Abandoned mines: level drifts one above the other, cross cuts between them, and inclines that climb through all levels
 * up to the open. At most one mine in each cell of 1.5 km, each with its own direction, size and layout.
 */
struct Mine {
    // m along the drifts and across them, from the middle
    float along;
    float across;
    float radius;

    // 0 .. 1, 0: no mine here
    float share;
    uint dice;
};

const float MINE_CELL = 1536.0;

// m between the levels, between the cross cuts, and of a passage: half its width, its height
const float MINE_LEVEL = 20.0, MINE_CROSS = 64.0, MINE_HALF = 1.7, MINE_RISE = 2.9;

// m below the ground, where the mines end
const float MINE_DEPTH = 240.0;

// an incline climbs by one level from cross cut to cross cut; m between the inclines above one another
const float MINE_GRADE = MINE_LEVEL / MINE_CROSS, MINE_INCLINES = 4.0 * MINE_LEVEL;

Mine mineAt(vec2 xz, uint seed) {
    Mine mine = Mine(0.0, 0.0, 0.0, 0.0, 0u);
    vec2 cell = floor(xz / MINE_CELL);
    uint h = hashLattice(ivec3(int(cell.x), 9, int(cell.y)), seed + 215u);
    if ((h & 7u) >= 3u) return mine;
    uint t = h * 0x9E3779B9u;
    vec2 q = xz - ((cell + 0.5) * MINE_CELL + 600.0 * (vec2(t & 1023u, (t >> 10) & 1023u) / 1023.0 - 0.5));
    mine.radius = 240.0 + 140.0 * float((t >> 20) & 255u) / 255.0;
    float away = length(q);
    if (away > mine.radius) return mine;
    vec2 way = normalize(vec2((h >> 3) & 31u, (h >> 8) & 31u) - 15.5);
    mine.along = dot(q, way);
    mine.across = dot(q, vec2(-way.y, way.x));
    mine.share = 1.0 - smoothstep(mine.radius - 50.0, mine.radius, away);
    mine.dice = t;
    return mine;
}

// m between the drifts of a mine, and the height of its level 0
float mineSpacing(uint dice) { return 44.0 + 8.0 * float((dice >> 5) & 3u); }
float mineBase(uint dice) { return 2.0 * float((dice >> 7) % 10u); }

/** Whether a piece of a drift (from cross cut i to the next one) or of a cross cut (from drift j to the next one) was dug. */
bool mineDug(Mine mine, int i, int j, int level, bool cross) {
    vec2 middle = vec2(cross ? float(i) : float(i) + 0.5, cross ? float(j) + 0.5 : float(j)) * vec2(MINE_CROSS, mineSpacing(mine.dice));
    if (dot(middle, middle) > (mine.radius - 45.0) * (mine.radius - 45.0)) return false;

    // where an incline meets the level there is always a way on
    if (cross && j == 0 && ((level - i) & 3) == 0) return true;
    return (hashLattice(ivec3(i, j, 2 * level + (cross ? 1 : 0)), mine.dice) >> 8) % 100u < (cross ? 45u : 80u);
}

/** Drifts are not quite straight: m aside at a place along them. */
float mineSway(float along, int j, int level) {
    float w = abs(2.0 * fract(along / 90.0 + 0.37 * float(j) + 0.21 * float(level)) - 1.0);
    return 1.8 * w * w * (3.0 - 2.0 * w) - 0.9;
}

/** Cross-section of a passage, flat floor and cut corners at the top: open below 0. aside, above: m from the middle of its floor */
float mineSection(float aside, float above) {
    return 0.5 * max(max(abs(aside) - MINE_HALF, abs(aside) + above - (MINE_HALF + MINE_RISE - 0.9)), max(above - MINE_RISE, -above));
}

/** m to the next dug piece along a passage of which this one was not dug; at: m along it, from the start of the piece */
float mineEnd(bool before, bool after, float at, float piece) {
    return min(before ? at : 1000.0, after ? piece - at : 1000.0);
}

/** closed: > 0 keeps the inclines from opening into water or a cliff. */
float mineDensity(Mine mine, float y, float depth, float closed) {
    // m around a passage where its density counts
    const float REACH = 3.0;
    if (mine.share <= 0.0 || depth > MINE_DEPTH + 10.0) return 1000.0;
    float spacing = mineSpacing(mine.dice), base = mineBase(mine.dice);
    float d = 1000.0;
    int level = int(floor((y - base - 1.5) / MINE_LEVEL + 0.5));
    float above = y - base - MINE_LEVEL * float(level);
    if (above > -REACH && above < MINE_RISE + REACH) {
        int j = int(floor(mine.across / spacing + 0.5));
        float aside = mine.across - float(j) * spacing - mineSway(mine.along, j, level);
        if (abs(aside) < MINE_HALF + REACH) {
            int i = int(floor(mine.along / MINE_CROSS));
            float end = mineDug(mine, i, j, level, false) ? 0.0
                      : mineEnd(mineDug(mine, i - 1, j, level, false), mineDug(mine, i + 1, j, level, false), mine.along - float(i) * MINE_CROSS, MINE_CROSS);
            d = min(d, max(mineSection(aside, above), 0.5 * (end - MINE_HALF)));
        }
        int i = int(floor(mine.along / MINE_CROSS + 0.5));
        aside = mine.along - float(i) * MINE_CROSS;
        if (abs(aside) < MINE_HALF + REACH) {
            j = int(floor(mine.across / spacing));
            float end = mineDug(mine, i, j, level, true) ? 0.0
                      : mineEnd(mineDug(mine, i, j - 1, level, true), mineDug(mine, i, j + 1, level, true), mine.across - float(j) * spacing, spacing);
            d = min(d, max(mineSection(aside, above), 0.5 * (end - MINE_HALF)));
        }

        // below the ground: only the inclines reach the open
        d += max(0.0, 9.0 - depth) * 0.45;
    }
    float aside = mine.across - 0.5 * spacing;
    if (abs(aside) < MINE_HALF + REACH) {
        above = y - base - MINE_GRADE * mine.along;
        above -= MINE_INCLINES * floor((above - 1.5) / MINE_INCLINES + 0.5);
        float end = 0.5 * (length(vec2(mine.along, mine.across)) - mine.radius + 20.0);
        d = min(d, max(mineSection(aside, above), end) + closed * max(0.0, 9.0 - depth) * 0.45);
    }
    return d + 0.5 * max(0.0, depth - MINE_DEPTH);
}

/** Everything the density needs that depends on xz only: computed once per vertical line. */
struct TerrainColumn {
    float height; // base height
    float mountain;
    float waterWeight;

    // of InlandWater
    float waterReach;
    float swamp;

    // 0 .. 1, ground without lumps (calmBiome)
    float calm;
    float mantleCeiling;
    Cliff cliff;
    CaveMouth mouth;
    Mine mine;
};

#ifdef WATER_NET_BINDING
TerrainColumn terrainColumn(vec2 xz, uint seed) {
    TerrainColumn column;
    InlandWater water;
    ZoneGround ground;
    column.height = baseHeightWater(xz, seed, column.mountain, water, column.cliff, ground);
    column.waterWeight = water.weight;
    column.waterReach = water.reach;
    column.swamp = swampWeight(column.height, ground.swamp);
    column.calm = ground.calm;
    column.mantleCeiling = min(mantleCeiling(xz, seed), column.height - 250.0);
    column.mouth = caveMouth(xz, column.cliff, seed);
    column.mine = mineAt(xz, seed);
    return column;
}
#endif // WATER_NET_BINDING

/** column: of p.xz, voxel: size of the voxels of the finest level that uses the point, decides which hollows exist there. */
float terrainDensity(TerrainColumn column, vec3 p, uint seed, float voxel) {
    float h = column.height;
    float noise = terrainNoise(p, column.mountain, column.waterWeight, column.swamp, column.calm, seed);
    float d = (h - p.y) * 0.12 + noise;
    Cliff cliff = column.cliff;
    CaveMouth mouth = column.mouth;
    bool atWall = cliff.rise > 0.0 && abs(cliff.line.distance) < CLIFF_REACH;
    if (atWall) {
        float wall = (cliff.line.distance + cliffBulge(cliff, p, seed)) * 0.4;
        float foot = (cliff.low - p.y) * 0.12 + noise;
        d = max(foot, min(foot + cliff.rise * 0.12, wall));
    }

    float depth = h - p.y;
    // mantle cavern at every LOD (unlike the caves): open between the floor and the ceiling
    d = min(d, max(p.y - column.mantleCeiling, MANTLE_FLOOR - p.y) * 0.12);

    // cenote pits are collapses: they open to the surface (karst only exists on land, so no sea seal either)
    if (pitsForVoxel(voxel)) d = min(d, min(pitDensity(p, h, column.waterReach, seed), mouthDensity(mouth, cliff, p, seed)));

    float caveWeight = caveWeightForVoxel(voxel);
    if (caveWeight <= 0.0) {
        return d;
    }
    // noise caves + fault fissures + lava tubes, all local pure functions
    // cave regions: about 60% of the rock has no noise caves (keeps the LOD-0 triangle budget underground)
    float region = smoothstep(-0.1, 0.2, gradientNoise(p / 420.0, seed + 13u));
    float wider = 0.0;
    if (mouth.open > 0.0) {
        // caves around the hall behind an entrance, also where the rock has none, and wide enough to join it
        vec3 q = vec3(mouth.along - MOUTH_LENGTH, p.y - cliff.low + MOUTH_DROP, mouth.across);
        float around = mouth.open * (1.0 - smoothstep(50.0, 120.0, length(q)));
        region = max(region, around);
        wider = 1.2 * around;
    }
    // the penalty grows without bound toward the region's edge: skipping the caves beyond it leaves no step
    float shape = region > 0.0 ? caveShape(p, depth, seed) + 3.0 * (1.0 / region - 1.0) - wider : 1000.0;
    float cave = min(shape, min(min(fissureDensity(p, seed), squeezeDensity(p, seed)), lavaTubeDensity(p, seed)));
    // under the sea the first ~100 m stay sealed (smoothstep needs edge0 < edge1, else undefined)
    cave += (1.0 - smoothstep(-2.0, 6.0, h)) * 8.0 * (1.0 - smoothstep(60.0, 120.0, depth));
    // seal the first meters below the surface; only strong cave values (big caverns) break through
    cave += max(0.0, 9.0 - depth) * 0.45;

    // the wall of a cliff stays closed too: only its entrances open to the outside
    if (atWall) cave += max(0.0, min(CLIFF_REACH - cliff.line.distance, p.y - cliff.low + 9.0)) * 0.45;
    // nothing hollow under the lava sea (the chunks below the mantle floor are never generated)
    cave += max(0.0, MANTLE_LAVA_LEVEL - p.y) * 0.5;

    // under the sea no one digs
    if (h > 6.0) cave = min(cave, mineDensity(column.mine, p.y, depth, atWall || column.waterWeight > 0.0 ? 1.0 : 0.0));
    return min(d, mix(d + 1.0, cave, caveWeight));
}

#endif
