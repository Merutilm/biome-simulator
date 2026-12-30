//
// Created by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-30.
//
// Cave surfaces, shared by the terrain, the dripstones and the probe GI. Includers: scene_common.glsl, density.glsl, climate.glsl.

#ifndef CAVE_GLSL
#define CAVE_GLSL

#include "cave_biome.glsl"

// light of the spots on the giant mushrooms, mean light of a crystal
const vec3 MUSHROOM_GLOW = vec3(0.35, 0.95, 0.85) * 2.5;
const float CRYSTAL_GLOW = 0.7;

// the colour of the light in the crystals: cyan to violet, changing over some 60 m
vec3 crystalColor(vec3 p) {
    return mix(vec3(0.25, 0.85, 1.0), vec3(0.70, 0.35, 1.0), smoothstep(-0.35, 0.35, gradientNoise(p / 60.0, 63u)));
}

// lava at a point: how far it covers the rock (0 .. 1) and the height of its skin (m)
struct Melt {
    float cover;
    float height;
};

/** Where lava lies in the lava caves, 0 .. 1, whatever the slope. Toward the edge of these caves the pools get smaller. */
float lavaCover(vec3 p, CaveShares cave) {
    if (cave.lava <= 0.001) return 0.0;
    float threshold = mix(0.10, 0.02, smoothstep(4000.0, 14500.0, -p.y)) + 0.6 * (1.0 - smoothstep(0.0, 0.8, cave.lava));
    float pool = gradientNoise(vec3(p.x, 0.4 * p.y, p.z) / 19.0, 64u) + 0.25 * gradientNoise(p / 4.5, 66u);
    return smoothstep(threshold, threshold + 0.03, pool);
}

/** Skin of the lava at xz: distance from the tears in it, 0 (melt) .. ~0.7; folded, as if it was stirred. near: with the finest wrinkles. */
float lavaSkin(vec2 xz, float t, bool near) {
    vec2 fold = vec2(gradientNoise(vec3(xz / 2.6, t * 0.035), 77u), gradientNoise(vec3(xz / 2.6, t * 0.035 + 9.0), 78u));
    vec2 q = xz + 2.3 * fold;
    float skin = gradientNoise(vec3(q / 1.7, t * 0.02), 79u) + 0.30 * gradientNoise(vec3(q / 0.45, t * 0.02), 80u);
    if (near) skin += 0.10 * gradientNoise(vec3(q / 0.14, 0.0), 83u);
    return abs(skin);
}

/**
 * Light of the lava at p, open: 0 .. 1, how wide the tears are, height: of its skin (m). It creeps downhill: the skin is carried along the flow for some
 * seconds, then a second copy, half a turn behind, has taken over (otherwise the shear would tear the pattern apart).
 */
vec3 meltGlow(vec3 p, vec3 n, float open, float t, out float height) {
    const float PERIOD = 9.0;
    vec2 flow = vec2(0.10, 0.06) + 0.75 * n.xz / max(n.y, 0.4);
    flow *= min(1.0, 0.55 / length(flow));
    float phase = t / PERIOD + 0.6 * gradientNoise(vec3(p.xz / 11.0, 0.3), 81u);
    bool near = distance(p, cameraWorld(scene)) < 14.0;
    float skin = 0.0;
    [[dont_unroll]] for (int k = 0; k < 2; ++k) {
        float age = fract(phase + 0.5 * float(k));
        vec2 start = p.xz - flow * (age - 0.5) * PERIOD + 37.0 * float(k);
        skin += (1.0 - abs(2.0 * age - 1.0)) * lavaSkin(start, t, near);
    }

    // fresh melt wells up here and there and drifts on, the skin over it is thin
    float fresh = smoothstep(-0.10, 0.45, gradientNoise(vec3((p.xz - flow * t * 0.25) / 6.5, t * 0.03), 82u));
    float heat = 1.0 - smoothstep(0.0, mix(0.10, 0.27, fresh) * open, skin);
    height = 0.10 * smoothstep(0.0, 0.25, skin) + 0.012 * sin(skin * 60.0) * smoothstep(0.08, 0.25, skin);

    // black, dark red, orange, yellow
    return vec3(1.0, 0.05 + 0.36 * heat, 0.07 * heat * heat) * (0.006 + 4.6 * heat * heat * heat);
}

/**
 * Light of the lava in the open. Farther away the skin breaks into plates of some 20 m, their gaps glow. relDistance: from the
 * camera (m), cooled: SurfaceSample.cooled: it turns black in patches, the last cracks glow longest.
 */
vec3 openLavaGlow(vec3 p, vec3 n, float cooled, float t, float relDistance, out float height) {
    if (cooled > 0.0) cooled = clamp(cooled + 3.2 * cooled * (1.0 - cooled) * gradientNoise(vec3(p.xz / 16.0, 5.5), 86u), 0.0, 1.0);
    float open = 1.0 - 0.85 * cooled, light = 1.0 - smoothstep(0.7, 1.0, cooled);
    height = 0.0;
    float far = smoothstep(60.0, 220.0, relDistance);
    vec3 near = far < 1.0 ? light * meltGlow(p, n, open, t, height) : vec3(0.0);
    height *= 1.0 - far;
    if (far <= 0.0) return near;
    vec2 flow = 0.75 * n.xz / max(n.y, 0.4);
    vec2 q = p.xz - flow * mod(t, 400.0) + 9.0 * vec2(gradientNoise(vec3(p.xz / 38.0, 0.02 * t), 84u), gradientNoise(vec3(p.xz / 38.0, 0.02 * t + 7.0), 85u));
    float skin = abs(gradientNoise(vec3(q / 27.0, 0.012 * t), 87u) + 0.35 * gradientNoise(vec3(q / 9.0, 0.02 * t), 88u) * (1.0 - smoothstep(500.0, 1200.0, relDistance)));

    // from far away only the mean of plates and gaps is seen
    float heat = mix(1.0 - smoothstep(0.0, 0.17 * open, skin), 0.5 * open, smoothstep(1200.0, 4000.0, relDistance));
    vec3 plates = vec3(1.0, 0.05 + 0.36 * heat, 0.07 * heat * heat) * (0.05 * open + 4.0 * heat * heat) * light;
    return mix(near, plates, far);
}

vec3 openLavaGlow(vec3 p, vec3 n, float cooled, float t, float relDistance) {
    float height;
    return openLavaGlow(p, n, cooled, t, relDistance, height);
}

/** 0 .. 1: how much of the point lava in the open covers, with a ragged edge. lava: SurfaceSample.lava */
float openLavaCover(vec3 p, vec3 n, float lava) {
    if (lava <= 0.0) return 0.0;
    return smoothstep(0.4, 0.6, lava + 0.3 * gradientNoise(p / 2.6, 89u) * (1.0 - abs(2.0 * lava - 1.0))) * smoothstep(-0.15, 0.05, n.y);
}

/**
 * gradientNoise of cells lattice cells per 64 m chunk, as fine as needed at any distance from the origin of the world.
 * chunkPos: position in the frame of chunk.
 */
float chunkNoise(vec3 chunkPos, ivec3 chunk, ivec3 cells, uint seed) {
    vec3 q = chunkPos * (vec3(cells) / 64.0);
    vec3 fl = floor(q);
    return gradientNoise(chunk * cells + ivec3(fl), q - fl, seed);
}

/** Self-emission (HDR), underground (and on trench floors). chunkPos: p in the camera's chunk frame, for the finest patterns. */
vec3 emission(vec3 p, vec3 chunkPos, vec3 n, float depthBelowSurface, float t, CaveShares cave, out Melt melt) {
    melt = Melt(0.0, 0.0);
    float below = -p.y;
    vec3 e = vec3(0.0);
    float caveMask = smoothstep(12.0, 25.0, depthBelowSurface);
    if (caveMask <= 0.0 && below < 9000.0) return e; // everything below is masked out

    // small crystals crowded along veins in the walls
    if (cave.crystal > 0.0) {
        float vein = smoothstep(0.90, 0.99, 1.0 - abs(gradientNoise(p / 7.0, 62u) + 0.3 * gradientNoise(p / 1.7, 71u))) *
                     smoothstep(0.0, 0.30, gradientNoise(p / 11.0, 61u));

        // their glitter, even farther away
        float near = 1.0 - smoothstep(15.0, 45.0, distance(p, cameraWorld(scene)));
        if (vein > 0.0) vein *= mix(0.25, smoothstep(0.10, 0.45, chunkNoise(chunkPos, scene.cameraChunk.xyz, ivec3(704), 72u)) *
                                      (1.0 + 1.6 * chunkNoise(chunkPos, scene.cameraChunk.xyz, ivec3(1984), 76u)), near);
        e += crystalColor(p) * 0.4 * vein * cave.crystal * caveMask;
    }

    // tiny fungi in the moss: a faint glow in dots, crowded here and there
    if (cave.mushroom > 0.0) {
        // per chunk
        const int CELLS = 384;

        vec3 q = chunkPos * (float(CELLS) / 64.0);
        uint h = hashLattice(scene.cameraChunk.xyz * CELLS + ivec3(floor(q)), 69u);
        vec3 centre = 0.3 + 0.4 * vec3(h & 255u, (h >> 8) & 255u, (h >> 16) & 255u) / 255.0;
        float crowd = smoothstep(-0.05, 0.35, gradientNoise(p / 3.0, 70u));
        float fungus = smoothstep(0.28, 0.08, distance(fract(q), centre)) * step(float(h >> 24) / 255.0, 0.5 * crowd);
        e += vec3(0.10, 0.55, 0.42) * 0.35 * fungus * cave.mushroom * caveMask;
    }
    if (cave.lava <= 0.0 && below < 9000.0) return e;

    // lava on the floors and down the gentle slopes, more of it toward the mantle; trench floors get sparse vents
    float floorFacing = smoothstep(0.50, 0.75, n.y);
    float heat = heatAt(p.y);
    float vents = step(9000.0, below) * (1.0 - caveMask) * smoothstep(0.55, 0.6, gradientNoise(p / 40.0, 65u));
    melt.cover = max(lavaCover(p, cave) * caveMask, vents) * floorFacing;
    if (melt.cover > 0.0) e += meltGlow(p, n, 1.0, t, melt.height) * melt.cover;

    // glowing cracks in the hot rock
    float crack = smoothstep(0.972, 0.992, 1.0 - abs(gradientNoise(p / 18.0, 67u) + 0.22 * gradientNoise(p / 4.0, 74u) + 0.08 * gradientNoise(p * 1.1, 75u)));
    crack *= smoothstep(0.05, 0.35, gradientNoise(p / 45.0, 68u) - 0.6 * (1.0 - smoothstep(0.0, 0.8, cave.lava))); // broken up: patches of cracked rock
    e += vec3(1.0, 0.25, 0.05) * 3.0 * crack * step(0.001, cave.lava) * max(0.6, smoothstep(10000.0, 14700.0, below)) * caveMask;
    return e * (0.85 + 0.15 * heat);
}

vec3 emission(vec3 p, vec3 n, float depthBelowSurface, float t, CaveShares cave) {
    Melt melt;
    return emission(p, p - vec3(scene.cameraChunk.xyz) * 64.0, n, depthBelowSurface, t, cave, melt);
}

// bumps with a crease along their feet, about -0.3 .. 0.7; cells: lattice cells per 64 m chunk
float caveBump(vec3 chunkPos, ivec3 chunk, ivec3 cells, uint seed) {
    float h = chunkNoise(chunkPos, chunk, cells, seed);
    return h + 0.35 * (sqrt(h * h + 0.004) - 0.063);
}

/**
 * Slope per cell (xyz) and height (w) of the bumps of a relief. ridged: sharp edges with hollows between them, about
 * -0.45 .. 0.35 (weathered rock, clods), otherwise like caveBump.
 */
vec4 bumpSlope(bool ridged, vec3 chunkPos, ivec3 chunk, ivec3 cells, uint seed) {
    vec3 q = chunkPos * (vec3(cells) / 64.0);
    vec3 fl = floor(q);
    vec4 noise = gradientNoiseSlope(chunk * cells + ivec3(fl), q - fl, seed);

    // width of the edges: wide enough for not flickering
    float bend = sqrt(noise.w * noise.w + (ridged ? 0.003 : 0.004));
    float turn = noise.w / bend;
    return ridged ? vec4(-turn * noise.xyz, 0.38 - bend) : vec4((1.0 + 0.35 * turn) * noise.xyz, noise.w + 0.35 * (bend - 0.063));
}

/**
 * One size of relief below the 2 m grid: adds the slope of its bumps to gradient and darkens the grooves (cavity).
 * ridged: see bumpSlope, cells: bumps per 64 m along each axis, steepness: slope of the flanks across
 * the narrowest axis, fade: distance (m) where it is gone (smaller than a pixel).
 */
void addRelief(bool ridged, vec3 chunkPos, ivec3 chunk, ivec3 cells, uint seed, float steepness, float fade, float relDistance,
               inout vec3 gradient, inout float cavity) {
    float strength = 1.0 - smoothstep(0.4 * fade, fade, relDistance);
    if (strength <= 0.0) return;
    vec3 aspect = vec3(cells) / float(max(cells.x, max(cells.y, cells.z)));
    vec4 bump = bumpSlope(ridged, chunkPos, chunk, cells, seed);
    gradient += bump.xyz * aspect * steepness * strength;
    cavity *= 1.0 - 0.75 * min(steepness, 0.6) * strength * (1.0 - smoothstep(-0.25, 0.15, bump.w));
}

// normal n bent by the gradient of a height field on the surface
vec3 bendNormal(vec3 n, vec3 gradient) {
    return normalize(n - (gradient - n * dot(gradient, n)));
}

/** Tint of dripstones: rusty and dark streaks where the water ran down, rings where the growth paused. About 0.4 .. 1.1. */
vec3 flowstone(vec3 p) {
    float run = gradientNoise(vec3(p.x * 2.6, p.y * 0.18, p.z * 2.6), 171u) + 0.5 * gradientNoise(vec3(p.x * 9.0, p.y * 0.5, p.z * 9.0), 172u);
    float ring = gradientNoise(vec3(p.x * 0.6, p.y * 5.0, p.z * 0.6), 173u);
    vec3 tint = mix(vec3(0.92, 0.88, 0.80), vec3(0.74, 0.54, 0.36), smoothstep(-0.10, 0.45, run + 0.35 * ring));
    return tint * (1.0 - 0.35 * smoothstep(0.15, 0.55, -run)) * (1.0 + 0.25 * ring);
}

/** Rough cave walls: relief in three sizes (1.6, 0.5 and 0.15 m). chunkPos: position in the camera's chunk frame. */
vec3 caveRoughness(vec3 chunkPos, ivec3 chunk, vec3 n, float relDistance, inout float cavity) {
    const int CELLS[3] = int[](40, 131, 427);
    const float FADE[3] = float[](150.0, 50.0, 12.0);
    const float STEEPNESS[3] = float[](0.36, 0.30, 0.24);
    vec3 gradient = vec3(0.0);
    for (int i = 0; i < 3; ++i) {
        // broken edges between the rounded sizes
        addRelief(i == 1, chunkPos, chunk, ivec3(CELLS[i]), 140u + uint(i), STEEPNESS[i], FADE[i], relDistance, gradient, cavity);
    }
    return bendNormal(n, gradient);
}

/**
 * Uneven ground and rock in the open, between the mesh and the textures. Soil: relief of 3 m and 0.9 m. Rock: beds that
 * stand out of the wall, joints running down across them and broken faces. steepness: 0 .. ~0.6, rock: 0 .. 1
 */
vec3 surfaceRelief(vec3 chunkPos, ivec3 chunk, vec3 n, float steepness, float rock, float relDistance, inout float cavity) {
    const ivec3 CELLS[5] = ivec3[](ivec3(21), ivec3(71), ivec3(9, 17, 11), ivec3(23, 10, 19), ivec3(67, 118, 73));
    const float FADE[5] = float[](350.0, 100.0, 700.0, 450.0, 100.0);
    const float WEIGHT[5] = float[](0.8, 1.0, 1.0, 0.8, 0.7);
    vec3 gradient = vec3(0.0);

    // bent a little: beds and joints along the axes would look woven
    if (rock > 0.02 && relDistance < FADE[2]) {
        vec3 q = chunkPos / 64.0, fl = floor(q);
        chunkPos += 6.0 * gradientNoiseSlope(chunk + ivec3(fl), q - fl, 201u).xyz;
    }
    for (int i = 0; i < 5; ++i) {
        float share = i < 2 ? 1.0 - rock : rock;
        if (share > 0.02) {
            addRelief(i != 4, chunkPos, chunk, CELLS[i], 146u + uint(i) * 11u, steepness * WEIGHT[i] * share, FADE[i], relDistance,
                      gradient, cavity);
        }
    }
    return bendNormal(n, gradient);
}

/** Snow carved by the wind: ridges along the x axis (the wind of the snowfall), 1.8 m apart, and finer ripples between them. */
vec3 snowRelief(vec3 chunkPos, ivec3 chunk, vec3 n, float steepness, float relDistance, inout float cavity) {
    const ivec3 CELLS[2] = ivec3[](ivec3(9, 16, 35), ivec3(47, 60, 160));
    const float FADE[2] = float[](350.0, 45.0);
    const float WEIGHT[2] = float[](1.0, 0.6);
    vec3 gradient = vec3(0.0);
    for (int i = 0; i < 2; ++i) {
        addRelief(true, chunkPos, chunk, CELLS[i], 148u + uint(i), steepness * WEIGHT[i], FADE[i], relDistance, gradient, cavity);
    }
    return bendNormal(n, gradient);
}

/**
 * Basalt walls that cracked into upright columns as they cooled: the flat sides of the columns and the joints across them
 * (on level ground stand real ones, CaveSpecies::BASALT_COLUMNS). geomN: normal of the mesh (what n adds to it stays on
 * the columns), strength: 0 .. 1.
 */
vec3 basaltColumns(vec3 chunkPos, ivec3 chunk, vec3 n, vec3 geomN, float strength, float relDistance, inout vec3 albedo, inout float cavity) {
    float wall = 1.0 - smoothstep(0.45, 0.8, abs(geomN.y));
    strength *= wall * (1.0 - smoothstep(70.0, 160.0, relDistance));
    if (strength <= 0.0) return n;

    // columns per chunk edge: 0.8 m wide
    const int COLUMNS = 80;
    vec2 q = chunkPos.xz * (float(COLUMNS) / 64.0);

    // no edge is quite straight
    q += 0.05 * vec2(caveBump(chunkPos, chunk, ivec3(190), 169u), caveBump(chunkPos, chunk, ivec3(190), 170u));
    ivec2 cell = ivec2(floor(q));
    vec2 centres[9];
    uint ids[9];
    int own = 0;
    [[dont_unroll]] for (int k = 0; k < 9; ++k) {
        ivec2 c = cell + ivec2(k % 3, k / 3) - 1;
        uint h = hashLattice(ivec3(c.x + chunk.x * COLUMNS, 7, c.y + chunk.z * COLUMNS), 164u);

        // every other row shifted by half a column: six neighbours
        float shift = ((c.y + chunk.z * COLUMNS) & 1) == 0 ? 0.25 : -0.25;
        centres[k] = vec2(c) + 0.5 + vec2(shift, 0.0) + 0.42 * (vec2(h & 0xFFFFu, h >> 16) / 65535.0 - 0.5);
        ids[k] = h;
        if (distance(q, centres[k]) < distance(q, centres[own])) own = k;
    }

    // the side that faces the way the wall does, and how near the next column is
    vec2 outward = n.xz / max(length(n.xz), 1e-3);
    vec2 side = outward;
    float facing = -1.0;
    float edge = 1.0;
    vec2 rim = outward;
    [[dont_unroll]] for (int k = 0; k < 9; ++k) {
        if (k != own) {
            vec2 toward = normalize(centres[k] - centres[own]);
            float gap = dot(0.5 * (centres[k] + centres[own]) - q, toward);
            if (gap < edge) {
                edge = gap;
                rim = toward;
            }
            float along = dot(toward, outward);
            if (along > facing) {
                facing = along;
                side = toward;
            }
        }
    }
    float shade = float(ids[own] & 255u) / 255.0;
    float spacing = mix(1.4, 4.5, fract(shade * 13.0));
    float level = chunkPos.y + 0.12 * dot(q - centres[own], vec2(shade - 0.5, 0.4));
    float joint = abs(fract(level / spacing + shade * 7.0) - 0.5) * spacing;
    float crack = max((1.0 - smoothstep(0.01, 0.01 + 0.05 * fract(shade * 29.0) + 0.015, edge)) * (1.0 - 0.6 * wall), 0.45 * (1.0 - smoothstep(0.01, 0.05, joint)) * wall);
    albedo *= mix(1.0, (0.75 + 0.5 * shade) * (1.0 - 0.8 * crack), strength);
    cavity *= 1.0 - 0.8 * crack * strength;
    vec3 flatSide = normalize(vec3(side.x, 0.35 * n.y, side.y));

    // each top broken off at its own angle, rounded toward the gap
    vec2 tilt = 0.45 * (vec2(shade, float((ids[own] >> 8) & 255u) / 255.0) - 0.5);
    float worn = 1.0 - smoothstep(0.0, 0.16, edge);
    vec3 top = normalize(vec3(tilt.x + 0.9 * worn * worn * rim.x, sign(n.y), tilt.y + 0.9 * worn * worn * rim.y));
    return normalize(mix(n, mix(top, flatSide, wall) + (n - geomN), 0.85 * strength));
}

/**
 * Holes that the gas left in basalt, from 6 cm down to a few mm: dark inside, their far edge lit. One bubble at most in
 * every cell of a lattice, wherever the surface happens to cut it: circles of all sizes. strength: 0 .. 1.
 */
vec3 vesicles(vec3 chunkPos, ivec3 chunk, vec3 n, float strength, float relDistance, inout vec3 albedo, inout float cavity) {
    // cells per chunk edge, turned against the axes: no rows on flat faces
    const int CELLS[3] = int[](170, 420, 1085);
    const mat3 TURN = mat3(3, -1, 1, 1, 3, -1, -1, 1, 3);

    const float FADE[3] = float[](45.0, 18.0, 7.0);
    const float FILLED[3] = float[](0.60, 0.80, 0.85);
    [[dont_unroll]] for (int i = 0; i < 3; ++i) {
        float near = strength * (1.0 - smoothstep(0.4 * FADE[i], FADE[i], relDistance));
        if (near > 0.0) {
            vec3 q = TURN * (chunkPos * (float(CELLS[i]) / 64.0));
            vec3 fl = floor(q);
            ivec3 c = chunk * CELLS[i];
            uint h = hashLattice(ivec3(3 * c.x + c.y - c.z, 3 * c.y + c.z - c.x, 3 * c.z + c.x - c.y) + ivec3(fl), 177u + uint(i));
            uint h2 = h * 0x9E3779B9u;
            float size = float(h2 >> 24) / 255.0;
            float radius = mix(0.12, 0.47, size * size);
            vec3 centre = 0.5 + (0.5 - radius) * (vec3(h & 255u, (h >> 8) & 255u, (h >> 16) & 255u) / 127.5 - 1.0);
            vec3 d = q - fl - centre;
            float r = length(d) / radius;
            if (r < 1.0 && float(h >> 24) / 255.0 < FILLED[i]) {
                float inside = near * smoothstep(1.0, 0.80, r);

                // the wall of the hole faces its middle
                vec3 toward = transpose(TURN) * d / (3.317 * radius);
                vec3 flatD = toward - n * dot(toward, n);
                n = normalize(n - 0.8 * inside * flatD);

                // hardly any light finds the way in and out again: otherwise they pass for bumps
                albedo *= 1.0 - inside * mix(0.90, 0.60, r * r);
                cavity *= 1.0 - 0.7 * inside;
            }
        }
    }
    return n;
}

/**
 * Water on cave rock: damp walls darker and glossier, wetter along streaks running down, puddles on level floors.
 * geomN: normal of the mesh, wetness: caveWetness. Shared by everything that stands in the caves.
 */
void caveSurface(vec3 p, vec3 geomN, float wetness, inout vec3 albedo, inout vec3 n, inout float roughness) {
    if (wetness <= 0.0) return;
    float steep = 1.0 - smoothstep(0.4, 0.8, abs(geomN.y));
    float streak = smoothstep(0.05, 0.3, gradientNoise(vec3(p.x * 0.9, p.y * 0.05, p.z * 0.9), 143u)) * steep;
    float film = wetness * mix(0.65, 1.0, streak);
    albedo *= 1.0 - 0.45 * film;
    roughness = mix(roughness, 0.32, film);
    float level = smoothstep(0.90, 0.97, geomN.y) * smoothstep(0.45, 0.8, wetness);
    if (level > 0.0) {
        float puddle = level * smoothstep(0.02, 0.10, gradientNoise(p / 3.5, 144u) + 0.15 * gradientNoise(p / 0.9, 145u));
        n = normalize(mix(n, vec3(0.0, 1.0, 0.0), puddle));
        albedo *= 1.0 - 0.4 * puddle;
        roughness = mix(roughness, 0.05, puddle);
    }
}

#endif
