//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Water that runs down the bark while it rains and some time after: dark tracks that keep to their ways, in them the
// water of the moment. Requires density.glsl (gradientNoise).

#ifndef TRUNK_WATER_GLSL
#define TRUNK_WATER_GLSL

// m from the camera: full strength, nothing left
const float RUNS_NEAR = 12.0;
const float RUNS_FAR = 28.0;

/**
 * x: how dark the bark is under the runs, y: the shining water in them, 0 .. 1. chunkPos: relative to the chunk of the camera,
 * chunk: its number, n: normal, wet: rainAt().x, t: s
 */
vec2 trunkRuns(vec3 chunkPos, ivec3 chunk, vec3 n, float wet, float t, float distance) {
    float seen = smoothstep(0.35, 0.8, wet) * (1.0 - smoothstep(RUNS_NEAR, RUNS_FAR, distance)) * (1.0 - smoothstep(0.45, 0.75, abs(n.y)));
    if (seen <= 0.0) return vec2(0.0);

    // long along the trunk, 20 cm and 7 cm wide; the noise repeats with nothing: the chunk is part of its place
    vec3 p = chunkPos + vec3(chunk & 63) * 64.0;

    // it feels its way around the scales of the bark
    p.xz += 0.030 * sin(p.y * vec2(2.3, 2.9) + p.zx * 3.0) + 0.012 * sin(p.y * vec2(7.9, 6.7) + p.zx * 5.0);
    float coarse = gradientNoise(vec3(p.x * 6.3, p.y * 0.55, p.z * 6.3), 221u);
    float track = smoothstep(0.02, 0.30, coarse);
    if (distance > 6.0) return vec2(track, 0.3 * track) * seen;
    float fine = gradientNoise(vec3(p.x * 14.0, p.y * 1.1 + 0.35 * coarse, p.z * 14.0), 222u);
    float run = smoothstep(0.05, 0.28, fine + 0.6 * coarse);

    // the water comes in surges, at every run at another time
    float surge = 0.55 + 0.45 * smoothstep(-0.25, 0.25, gradientNoise(vec3(p.x * 3.0, p.y * 1.3 + t * 0.42, p.z * 3.0), 221u));
    float closeUp = 1.0 - smoothstep(4.0, 6.0, distance);

    // only the middle of a run is thick enough to shine
    float thread = smoothstep(0.17, 0.36, fine + 0.6 * coarse);
    return vec2(max(track, 0.9 * run * closeUp), mix(0.3 * track, thread * surge, closeUp)) * seen;
}

#endif
