#ifndef TRAILS_GLSL
#define TRAILS_GLSL
//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// The paths that animals tread into the grass, and the warrens some of them lead to. Mirrors src/terrain/Trails.hpp line by
// line. Include density.glsl before, and climate.glsl for trailShare.

const float TRAIL_CELL = 90.0;
const float TRAIL_EDGE = 4.0;
const uint TRAIL_CHANCE = 256u;
const uint WARREN_CHANCE = 123u;
const float WARREN_REACH = 8.0;
const uint MAX_HOLES = 5u;

struct TrailPoint {
    float distance;
    float halfWidth;
    float wear;
};

float trailRegion(vec2 xz, uint seed) { return smoothstep(0.0, 0.10, gradientNoise(vec3(xz / 400.0, 1.7), seed + 234u)); }

vec2 trailPlane(vec2 xz, uint seed) {
    vec2 q = vec2(0.891007 * xz.x - 0.453990 * xz.y, 0.453990 * xz.x + 0.891007 * xz.y);
    q += 22.0 * vec2(gradientNoise(vec3(xz / 130.0, 3.1), seed + 231u), gradientNoise(vec3(xz / 130.0, 47.6), seed + 231u));
    q += 5.0 * vec2(gradientNoise(vec3(xz / 31.0, 3.1), seed + 232u), gradientNoise(vec3(xz / 31.0, 47.6), seed + 232u));
    q += 1.2 * vec2(gradientNoise(vec3(xz / 8.0, 3.1), seed + 233u), gradientNoise(vec3(xz / 8.0, 47.6), seed + 233u));
    return q;
}

uint trailDice(ivec2 cell, uint seed) { return hashLattice(ivec3(cell.x, 31, cell.y), seed + 231u); }

vec2 trailNode(ivec2 cell, uint seed) {
    uint h = hashLattice(ivec3(cell.x, 32, cell.y), seed + 231u);
    return (vec2(cell) + 0.15 + 0.7 * vec2(h & 1023u, (h >> 10) & 1023u) / 1023.0) * TRAIL_CELL;
}

ivec2 trailStep(uint k) { return ivec2(k == 1u ? 0 : (k == 3u ? -1 : 1), k == 0u ? 0 : 1); }

bool trailOpen(uint dice, uint k) { return finishHash(dice + k * 0x9E3779B9u) % 1024u < TRAIL_CHANCE; }

uint trailMeeting(ivec2 cell, uint seed) {
    uint dice = trailDice(cell, seed);
    uint meeting = 0u;
    [[dont_unroll]] for (uint k = 0u; k < 4u; ++k) {
        meeting += trailOpen(dice, k) ? 1u : 0u;
        meeting += trailOpen(trailDice(cell - trailStep(k), seed), k) ? 1u : 0u;
    }
    return meeting;
}

TrailPoint trailAt(vec2 xz, uint seed) {
    TrailPoint at = TrailPoint(TRAIL_EDGE, 0.0, 0.0);
    float region = trailRegion(xz, seed);
    if (region <= 0.0) return at;
    vec2 q = trailPlane(xz, seed);
    ivec2 cell = ivec2(floor(q / TRAIL_CELL));
    float nearest = TRAIL_EDGE;
    float along = 0.0, reach = 1.0;
    ivec2 from = ivec2(0), to = ivec2(0);
    uint own = 0u;
    [[dont_unroll]] for (uint i = 0u; i < 36u; ++i) {
        uint k = i & 3u;
        ivec2 there = cell + ivec2(int((i >> 2) % 3u) - 1, int((i >> 2) / 3u) - 1);
        uint dice = trailDice(there, seed);
        if (trailOpen(dice, k)) {
            vec2 a = trailNode(there, seed);
            vec2 way = trailNode(there + trailStep(k), seed) - a;
            float t = clamp(dot(q - a, way) / dot(way, way), 0.0, 1.0);
            vec2 off = q - a - way * t;
            float d = length(off);
            if (d < nearest) {
                nearest = d;
                at.distance = off.x * way.y - off.y * way.x < 0.0 ? -d : d;
                along = t;
                reach = length(way);
                from = there;
                to = there + trailStep(k);
                own = finishHash(dice ^ (k + 1u) * 0x68E31DA4u);
            }
        }
    }
    if (nearest >= TRAIL_EDGE) return at;
    at.halfWidth = 0.17 + 0.13 * float(own & 1023u) / 1023.0;

    // stretches that are hardly used any more grow over
    at.wear = region * (0.55 + 0.45 * float((own >> 10) & 1023u) / 1023.0) *
              smoothstep(-0.30, 0.05, gradientNoise(vec3(xz / 23.0, 8.9), seed + 234u));

    // a path that joins no other one runs out
    if (trailMeeting(from, seed) < 2u) at.wear *= smoothstep(0.0, 14.0, along * reach);
    if (trailMeeting(to, seed) < 2u) at.wear *= smoothstep(0.0, 14.0, (1.0 - along) * reach);
    return at;
}

struct Warren {
    uint holes;
    uint dice;
    vec2 middle;
};

/** The warren of a cell, without holes where there is none. */
Warren warrenOf(ivec2 cell, uint seed) {
    Warren warren = Warren(0u, 0u, vec2(0.0));
    uint h = hashLattice(ivec3(cell.x, 33, cell.y), seed + 231u);
    if (h % 1024u >= WARREN_CHANCE || trailMeeting(cell, seed) == 0u) return warren;
    warren.dice = finishHash(h);
    warren.holes = 2u + warren.dice % 4u;
    warren.middle = trailNode(cell, seed);
    return warren;
}

bool warrenForsaken(Warren warren, uint i) { return i > 0u && (finishHash(warren.dice + i * 0x9E3779B9u) >> 24 & 7u) < 5u; }

/** Place of hole i in the plane of trailPlane. */
vec2 warrenHole(Warren warren, uint i) {
    uint own = finishHash(warren.dice + i * 0x9E3779B9u);
    float angle = 2.4 * float(i) + 1.6 * float(own & 1023u) / 1023.0;
    float far = 1.6 + 0.75 * float(i) + 1.2 * float((own >> 10) & 1023u) / 1023.0;
    return warren.middle + far * vec2(cos(angle), sin(angle));
}

float warrenAt(vec2 xz, uint seed) {
    if (trailRegion(xz, seed) <= 0.0) return 0.0;
    vec2 q = trailPlane(xz, seed);
    Warren warren = warrenOf(ivec2(floor(q / TRAIL_CELL)), seed);
    if (warren.holes == 0u) return 0.0;
    float ragged = WARREN_REACH * (1.0 + 0.9 * gradientNoise(vec3(xz / 4.3, 5.3), seed + 233u));
    float cover = 0.5 * smoothstep(ragged, 0.55 * ragged, length(q - warren.middle));
    [[dont_unroll]] for (uint i = 0u; i < warren.holes; ++i) {
        cover = max(cover, smoothstep(2.1, 0.9, length(q - warrenHole(warren, i)) + (warrenForsaken(warren, i) ? 0.35 : 0.0)));
    }
    return cover;
}

#ifdef CLIMATE_GLSL
/** The biomes, a bit for each, where enough grass grows, on firm soil, for a path to show. */
const uvec2 GRAZED = uvec2(
        1u << BIOME_RAINFOREST | 1u << BIOME_SAVANNA | 1u << BIOME_TEMPERATE | 1u << BIOME_GRASSLAND | 1u << BIOME_CONIFEROUS | 1u << BIOME_TUNDRA |
        1u << BIOME_ALPINE | 1u << BIOME_AUTUMN | 1u << BIOME_CHERRY | 1u << BIOME_LAVENDER | 1u << BIOME_MOSS_TUNDRA | 1u << BIOME_BIRCH |
        1u << BIOME_REDWOOD | 1u << BIOME_TEMPERATE_RAINFOREST | 1u << BIOME_MOSS_FOREST | 1u << BIOME_FLOWER_MEADOW | 1u << BIOME_HEATH |
        1u << BIOME_GINKGO | 1u << BIOME_TERRACE_STEPPE,
        1u << (BIOME_MEDITERRANEAN - 32u) | 1u << (BIOME_BAOBAB - 32u) | 1u << (BIOME_RED_SAVANNA - 32u) | 1u << (BIOME_DRY_FOREST - 32u) |
        1u << (BIOME_CLOUD_FOREST - 32u) | 1u << (BIOME_KARST - 32u) | 1u << (BIOME_OASIS - 32u));

bool grazed(uint biome) { return (GRAZED[biome >> 5u] >> (biome & 31u) & 1u) != 0u; }

/** 0 .. 1, how much of a path the ground of a place shows. up: height of its normal, animals avoid slopes beyond 22 degrees */
float trailShare(BiomeSample bs, float up) {
    return mix(grazed(bs.primary) ? 1.0 : 0.0, grazed(bs.secondary) ? 1.0 : 0.0, bs.blend) * smoothstep(0.905, 0.945, up);
}
#endif

#endif
