//
// Created by Claude Opus 5.6 on 2026-12-26.
//
// Cave surfaces, shared by the terrain, the dripstones and the probe GI. Includers: scene_common.glsl, density.glsl.

#ifndef CAVE_GLSL
#define CAVE_GLSL

// self-emission (HDR), underground (and on trench floors)
vec3 emission(vec3 p, vec3 n, float depthBelowSurface, float t) {
    float below = -p.y;
    vec3 e = vec3(0.0);
    float caveMask = smoothstep(12.0, 25.0, depthBelowSurface);
    if (caveMask <= 0.0 && below < 9000.0) return e; // everything below is masked out

    // crystal clusters (0.8 - 8 km): sparse spots, cyan to violet
    float cluster = smoothstep(0.15, 0.35, gradientNoise(p / 120.0, 61u));
    float spot = smoothstep(0.52, 0.62, gradientNoise(p / 5.0, 62u)) * cluster;
    float band = smoothstep(800.0, 1500.0, below) * (1.0 - smoothstep(7000.0, 8000.0, below));
    vec3 crystal = mix(vec3(0.25, 0.85, 1.0), vec3(0.70, 0.35, 1.0), gradientNoise(p / 60.0, 63u) * 0.5 + 0.5);
    e += crystal * 3.0 * spot * band * caveMask;

    // lava pools on cave floors below 4 km, more of them toward the mantle; trench floors get sparse vents
    float floorFacing = smoothstep(0.70, 0.90, n.y);
    float heat = heatAt(p.y);
    float threshold = mix(0.62, 0.05, smoothstep(4000.0, 14500.0, below));
    float pool = fbm(vec3(p.xz / 22.0, t * 0.03), 3, 64u);
    float lavaMask = smoothstep(threshold, threshold + 0.06, pool) * floorFacing * step(4000.0, below);
    float vents = step(9000.0, below) * (1.0 - caveMask) * smoothstep(0.55, 0.6, gradientNoise(p / 40.0, 65u));
    vec3 lava = mix(vec3(1.0, 0.22, 0.03), vec3(1.0, 0.62, 0.15), fbm(vec3(p.xz / 6.0, t * 0.08), 2, 66u) * 0.5 + 0.5);
    e += lava * 7.0 * max(lavaMask * caveMask, vents * floorFacing);

    // glowing cracks in the hot rock (>10 km)
    float crack = smoothstep(0.972, 0.992, 1.0 - abs(gradientNoise(p / 18.0, 67u)));
    crack *= smoothstep(0.05, 0.35, gradientNoise(p / 45.0, 68u)); // broken up: patches of cracked rock
    e += vec3(1.0, 0.25, 0.05) * 3.0 * crack * smoothstep(10000.0, 14700.0, below) * caveMask;
    return e * (0.85 + 0.15 * heat);
}

// bumps with a crease along their feet, about -0.3 .. 0.7; cells: lattice cells per 64 m chunk
float caveBump(vec3 chunkPos, ivec3 chunk, ivec3 cells, uint seed) {
    vec3 q = chunkPos * (vec3(cells) / 64.0);
    vec3 fl = floor(q);
    float h = gradientNoise(chunk * cells + ivec3(fl), q - fl, seed);
    return h + 0.35 * abs(h);
}

// sharp edges with hollows between them, about -0.45 .. 0.35 (weathered rock, clods); cells as above
float ridgeBump(vec3 chunkPos, ivec3 chunk, ivec3 cells, uint seed) {
    vec3 q = chunkPos * (vec3(cells) / 64.0);
    vec3 fl = floor(q);
    return 0.35 - abs(gradientNoise(chunk * cells + ivec3(fl), q - fl, seed));
}

/**
 * One size of relief below the 2 m grid: adds the slope of its bumps to gradient and darkens the grooves (cavity).
 * ridged: ridgeBump instead of caveBump, cells: bumps per 64 m along each axis, steepness: slope of the flanks across
 * the narrowest axis, fade: distance (m) where it is gone (smaller than a pixel).
 */
void addRelief(bool ridged, vec3 chunkPos, ivec3 chunk, ivec3 cells, uint seed, float steepness, float fade, float relDistance,
               inout vec3 gradient, inout float cavity) {
    float strength = 1.0 - smoothstep(0.4 * fade, fade, relDistance);
    if (strength <= 0.0) return;
    vec3 e = 0.12 * 64.0 / vec3(cells);
    vec3 aspect = vec3(cells) / float(max(cells.x, max(cells.y, cells.z)));
#define RELIEF_AT(q) (ridged ? ridgeBump(q, chunk, cells, seed) : caveBump(q, chunk, cells, seed))
    float h = RELIEF_AT(chunkPos);
    vec3 ahead = vec3(RELIEF_AT(chunkPos + vec3(e.x, 0, 0)), RELIEF_AT(chunkPos + vec3(0, e.y, 0)),
                      RELIEF_AT(chunkPos + vec3(0, 0, e.z)));
#undef RELIEF_AT
    gradient += (ahead - h) / 0.12 * aspect * steepness * strength;
    cavity *= 1.0 - 0.75 * min(steepness, 0.6) * strength * (1.0 - smoothstep(-0.25, 0.15, h));
}

// normal n bent by the gradient of a height field on the surface
vec3 bendNormal(vec3 n, vec3 gradient) {
    return normalize(n - (gradient - n * dot(gradient, n)));
}

/** Rough cave walls: relief in three sizes (1.6, 0.5 and 0.15 m). chunkPos: position in the camera's chunk frame. */
vec3 caveRoughness(vec3 chunkPos, ivec3 chunk, vec3 n, float relDistance, inout float cavity) {
    const int CELLS[3] = int[](40, 131, 427);
    const float FADE[3] = float[](150.0, 50.0, 12.0);
    const float STEEPNESS[3] = float[](0.60, 0.50, 0.30);
    vec3 gradient = vec3(0.0);
    for (int i = 0; i < 3; ++i) {
        addRelief(false, chunkPos, chunk, ivec3(CELLS[i]), 140u + uint(i), STEEPNESS[i], FADE[i], relDistance, gradient, cavity);
    }
    return bendNormal(n, gradient);
}

/**
 * Uneven ground and rock in the open, between the mesh and the textures. Soil: relief of 3 m and 0.9 m. Rock: beds that
 * stand out of the wall, joints running down across them and broken faces. steepness: 0 .. ~0.6, rock: 0 .. 1
 */
vec3 surfaceRelief(vec3 chunkPos, ivec3 chunk, vec3 n, float steepness, float rock, float relDistance, inout float cavity) {
    const ivec3 CELLS[5] = ivec3[](ivec3(21), ivec3(71), ivec3(7, 27, 8), ivec3(23, 5, 19), ivec3(67, 118, 73));
    const float FADE[5] = float[](350.0, 100.0, 700.0, 450.0, 100.0);
    const float WEIGHT[5] = float[](0.8, 1.0, 1.0, 0.8, 0.7);
    vec3 gradient = vec3(0.0);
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
