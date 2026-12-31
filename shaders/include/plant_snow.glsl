//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Snow that lies on trees, stones and logs (climate::snow_load says how much). Requires terrain_shading.glsl and wind.glsl.

#ifndef PLANT_SNOW_GLSL
#define PLANT_SNOW_GLSL

// m: from there on the needles and the snow of a crown are one colour
const float SNOW_BLURRED_FROM = 80.0;
const float SNOW_BLURRED = 160.0;

/** What faces up is covered, the more the steeper: 0 .. 1. up: height of the normal and what tears the edge */
float snowCovered(float load, float up) {
    float edge = mix(0.95, 0.35, load);
    return smoothstep(edge - 0.14, edge + 0.14, up);
}

/**
 * On a leaf card: it lies on the upper side, from below one sees the needles. face: normal of the card toward the eye,
 * torn: about -0.5 .. 0.5, from the texture of the card
 */
float snowOnLeaves(float load, vec3 face, float torn, float distance) {
    float seen = snowCovered(load, 0.12 + face.y + torn);
    return mix(seen, SNOW_CROWN_SHARE * load, smoothstep(SNOW_BLURRED_FROM, SNOW_BLURRED, distance));
}

/** On wood and stone: on top, and the wind has blown it against the trunks from one side. chunkPos: p in the frame of chunk */
float snowOnSolid(float load, vec3 chunkPos, ivec3 chunk, vec3 n, bool rock, float distance) {
    float torn = 0.0;
    if (distance < 80.0) torn += 0.30 * chunkNoise(chunkPos, chunk, ivec3(96), 227u) * (1.0 - smoothstep(60.0, 80.0, distance));
    if (distance < 25.0) torn += 0.16 * chunkNoise(chunkPos, chunk, ivec3(416), 228u) * (1.0 - smoothstep(18.0, 25.0, distance));
    float covered = snowCovered(load, n.y + torn);
    if (!rock) {
        float windward = -dot(n.xz, WIND_DIRECTION);
        covered = max(covered, 0.9 * load * smoothstep(0.80, 0.96, windward + 1.1 * torn));
    }
    return covered;
}

/** Normal of a cushion of snow with small hollows and lumps, up to 14 m away. chunkPos: p in the frame of chunk */
vec3 snowBumps(vec3 n, vec3 chunkPos, ivec3 chunk, float distance) {
    float strength = 1.0 - smoothstep(6.0, 14.0, distance);
    if (strength <= 0.0) return n;
    const ivec3 CELLS = ivec3(832);
    vec3 bumps = vec3(chunkNoise(chunkPos, chunk, CELLS, 229u), 0.0, chunkNoise(chunkPos.zyx, chunk.zyx, CELLS, 230u));
    return normalize(n + 0.75 * strength * bumps);
}

#endif
