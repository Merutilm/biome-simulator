//
// Created by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//
// Flowers of the grass tufts (generateGrassTuft): their outline (grass_depth.frag) and their colours (vegetation.frag);
// blossoms on the leaf cards of trees (blossomAt).
// uv of a head: -1 .. 1 on both sides of its middle; of a spike: x -1 .. 1 across, y 0 .. 1 along the stem, a triangle
// that is as wide as 1 - y. seed: 0 .. 15, one per tuft.

const uint FLOWER_NONE = 0u;
const uint FLOWER_BUTTERCUP = 1u;
const uint FLOWER_DAISY = 2u;
const uint FLOWER_CRANESBILL = 3u;
const uint FLOWER_LAVENDER = 4u;
const uint FLOWER_HEATHER = 5u;
const uint FLOWER_COTTON = 6u;

const float FLOWER_TURN = 6.2831853;

// bit of the kind of a leaf card: a cluster of blossoms instead of leaves
const uint LEAF_BLOSSOM = 32u;

float flowerHash(float x) { return fract(sin(x * 12.9898) * 43758.547); }

float petalCount(uint flower, float seed) {
    return flower == FLOWER_DAISY ? 13.0 + floor(flowerHash(seed + 3.0) * 6.0) : 5.0;
}

/** Place in the petal at uv: x -1 .. 1 from one side to the other, y which of the petals. */
vec2 petalAt(uint flower, vec2 uv, float seed) {
    float turn = atan(uv.y, uv.x) / FLOWER_TURN + 0.5;
    float place = turn * petalCount(flower, seed);
    return vec2(fract(place) * 2.0 - 1.0, floor(place));
}

/** How far the petals reach from the middle in the direction of uv. */
float petalReach(uint flower, vec2 uv, float seed) {
    vec2 petal = petalAt(flower, uv, seed);
    float side = abs(petal.x);
    float reach = 0.88 + 0.12 * flowerHash(petal.y * 7.0 + seed);
    if (flower == FLOWER_DAISY) {
        // narrow petals with a gap between them
        return side > 0.80 ? 0.34 : reach * (1.0 - 0.10 * side * side * side);
    }
    if (flower == FLOWER_CRANESBILL) return reach * (1.0 - 0.52 * side * side * side - 0.10 * smoothstep(0.30, 0.0, side));
    return reach * (1.0 - 0.36 * side * side * side * side);
}

/** Whether a flower covers uv. pixel: size of a pixel in uv; where it is too large for petals the whole head is covered. */
bool flowerCovers(uint flower, vec2 uv, float seed, float pixel) {
    float resolved = 1.0 - smoothstep(0.20, 0.60, pixel);
    if (flower <= FLOWER_CRANESBILL) return length(uv) < mix(0.80, petalReach(flower, uv, seed), resolved);
    if (flower == FLOWER_LAVENDER) {
        // whorls of small flowers, the lowest one apart from the others
        float whorl = abs(sin(uv.y * 3.14159 * 9.0 + 0.9 * uv.x));
        float ragged = flowerHash(floor(uv.y * 27.0) + (uv.x < 0.0 ? 60.0 : 0.0) + seed * 3.0);
        float width = 0.62 * (1.0 - 0.75 * uv.y) * mix(0.8, 0.60 + 0.28 * whorl + 0.20 * ragged, resolved);
        return abs(uv.x) < width && (uv.y > 0.22 || uv.y < 0.14 || resolved < 0.5 || abs(uv.x) < 0.10);
    }
    if (flower == FLOWER_HEATHER) {
        // little bells close together along a slender stem, no two alike
        float row = uv.y * 13.0 + (uv.x < 0.0 ? 0.5 : 0.0);
        float bell = flowerHash(floor(row) + seed * 3.0 + (uv.x < 0.0 ? 40.0 : 0.0));
        float up = fract(row) * 2.0 - 1.0;
        float width = min(0.36, 0.9 * (1.0 - uv.y)) * mix(0.8, (0.55 + 0.45 * bell) * sqrt(max(1.0 - 0.85 * up * up, 0.0)), resolved);
        return abs(uv.x) < max(width, 0.05);
    }

    // cotton grass: a tuft of hairs
    vec2 q = (uv - vec2(0.0, 0.34)) / vec2(0.55, 0.33);
    float hair = flowerHash(floor((atan(q.y, q.x) / FLOWER_TURN + 0.5) * 34.0) + seed * 5.0);
    return length(q) < mix(0.85, 0.62 + 0.38 * hair, resolved);
}

/** Colour of a flower at uv. petals: colour of the vertices. dome: slope of the surface along uv, for the normal. */
vec3 flowerColor(uint flower, vec2 uv, float seed, vec3 petals, float detail, out vec2 dome) {
    float r = length(uv);
    vec2 outward = uv / max(r, 1e-3);
    if (flower > FLOWER_CRANESBILL) {
        dome = vec2(uv.x * 0.8, 0.0);
        if (flower == FLOWER_COTTON) return petals * (0.86 + 0.2 * uv.y);
        float speck = flowerHash(floor(uv.x * 5.0) + floor(uv.y * 14.0) * 17.0 + seed);
        return petals * mix(1.0, 0.65 + 0.7 * speck, detail);
    }
    vec2 petal = petalAt(flower, uv, seed);
    float side = abs(petal.x);
    vec3 color = petals;

    // a cornflower blue, a pink or a violet one; lemon or golden yellow
    float hue = flowerHash(seed + 11.0);
    if (flower == FLOWER_CRANESBILL) {
        color *= hue < 0.33 ? vec3(0.55, 0.95, 1.05) : hue < 0.6 ? vec3(1.35, 0.90, 0.75) : vec3(1.0);
    } else if (flower == FLOWER_BUTTERCUP) {
        color *= vec3(1.0, 0.86 + 0.18 * hue, 1.0);
    }

    // the petals fold along their middle, get darker toward the heart of the flower and carry fine veins
    float vein = 0.5 + 0.5 * cos(petal.x * (flower == FLOWER_DAISY ? 9.4 : 22.0));
    color *= (0.72 + 0.32 * smoothstep(0.15, 0.75, r)) * mix(1.0, 0.90 + 0.12 * vein, detail);
    color *= mix(1.0, 1.0 - 0.22 * smoothstep(0.65, 1.0, side), detail);
    dome = -outward * 0.45 + vec2(-outward.y, outward.x) * petal.x * 0.30 * detail;

    float heart = flower == FLOWER_DAISY ? 0.30 : flower == FLOWER_BUTTERCUP ? 0.24 : 0.13;
    float middle = 1.0 - smoothstep(heart * 0.85, heart * 1.1, r);
    if (middle > 0.0) {
        float grain = flowerHash(floor(uv.x * 26.0) * 3.1 + floor(uv.y * 26.0) * 7.7);
        vec3 stamens = flower == FLOWER_DAISY ? vec3(0.86, 0.55, 0.05) : flower == FLOWER_BUTTERCUP ? vec3(0.72, 0.50, 0.04) : vec3(0.82, 0.78, 0.62);
        color = mix(color, stamens * mix(1.0, 0.70 + 0.5 * grain, detail) * (1.0 - 0.35 * smoothstep(0.5, 1.0, r / heart)), middle);
        dome = mix(dome, uv / heart * 0.7, middle);
    }
    return color;
}

/**
 * Blossoms on a card (uv 0 .. 1, base to tip): five petals each, in a grid whose rows are shifted. xy: place in the
 * blossom at uv (-1 .. 1), z: its number, w: 1 where a blossom is, else 0. pixel: size of a pixel in uv.
 */
vec4 blossomAt(vec2 uv, float pixel) {
    const vec2 GRID = vec2(8.0, 11.0);
    float row = floor(uv.y * GRID.y);
    vec2 place = vec2(uv.x * GRID.x + 0.5 * mod(row, 2.0), uv.y * GRID.y);
    vec2 cell = floor(place);
    float number = cell.x + 13.0 * cell.y;

    // no two alike in place, turn and size
    vec2 shift = vec2(flowerHash(number + 1.0), flowerHash(number + 5.0)) - 0.5;
    vec2 q = (fract(place) - 0.5 - 0.22 * shift) * 2.0 / (0.86 + 0.24 * flowerHash(number + 9.0));
    float turn = FLOWER_TURN * flowerHash(number + 13.0);
    q = mat2(cos(turn), sin(turn), -sin(turn), cos(turn)) * q;

    // the cluster is round, and some places in it are empty
    vec2 middle = (cell + 0.5 - vec2(0.5 * mod(row, 2.0), 0.0)) / GRID - 0.5;
    bool there = length(middle * vec2(1.9, 1.75)) < 0.80 + 0.25 * flowerHash(number + 17.0) && flowerHash(number + 21.0) > 0.10;
    return vec4(q, number, there && flowerCovers(FLOWER_CRANESBILL, q, number, pixel * 2.0 * GRID.y) ? 1.0 : 0.0);
}
