//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Snow that lies on trees, stones and logs (climate::snow_load says how much). Requires terrain_shading.glsl and wind.glsl.

#ifndef PLANT_SNOW_GLSL
#define PLANT_SNOW_GLSL

// m: from there on the needles and the snow of a crown are one colour
const float SNOW_BLURRED_FROM = 80.0;
const float SNOW_BLURRED = 160.0;

// needles in the shade of the snow
const vec3 SNOW_UNDERSIDE = vec3(0.030, 0.045, 0.025);

/** What faces up is covered, the more the steeper: 0 .. 1. up: height of the normal and what tears the edge */
float snowCovered(float load, float up) {
    float edge = mix(0.95, 0.35, load);
    return smoothstep(edge - 0.14, edge + 0.14, up);
}

/**
 * On a leaf card: it lies on the upper side, from below one sees the needles. Little snow slides off where the ground beneath is
 * not white either. face: normal of the card toward the eye, torn: about -0.5 .. 0.5, from the texture of the card
 */
float snowOnLeaves(float load, vec3 face, float torn, float distance) {
    float seen = snowCovered(load, mix(-0.25, 0.12, smoothstep(0.15, 0.55, load)) + face.y + torn);

    // steep twigs hold some as well, which from a few steps away is a shimmer between the needles
    seen = max(seen, 0.5 * SNOW_CROWN_SHARE * load * smoothstep(25.0, SNOW_BLURRED_FROM, distance));
    return mix(seen, SNOW_CROWN_SHARE * load, smoothstep(SNOW_BLURRED_FROM, SNOW_BLURRED, distance));
}

/**
 * On a card of needles: 0 on the twig .. 1 or -1 where most of its needles end, some reach 1.25. The twig and the lengths are
 * those of bakeNeedles (MaterialBake.cpp), which fill only the middle third of the card. along: 0 .. 1 from the base to the tip
 */
float needlePlace(vec2 uv, out float along) {
    along = clamp((uv.y - 0.02) / 0.9, 0.0, 1.0);
    return (uv.x - 0.5 - 0.05 * sin(3.0 * along)) / (0.15 - 0.05 * along);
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

/**
 * Normal of a cushion of snow with lumps and grains, up to 14 m away. place: on its host (m), thickness: m, lit: how much light
 * reaches the hollows between the lumps and the rim that lies in the needles
 */
vec3 snowBumps(vec3 n, vec3 place, float thickness, float distance, out float lit) {
    float strength = 1.0 - smoothstep(6.0, 14.0, distance);
    lit = mix(0.72, 1.0, smoothstep(0.0, 0.045, thickness));
    if (strength <= 0.0) return n;
    vec4 lumps = gradientNoiseSlope(ivec3(floor(place * 17.0)), fract(place * 17.0), 229u);
    float grains = 1.0 - smoothstep(2.0, 5.0, distance);
    vec4 fine = grains > 0.0 ? gradientNoiseSlope(ivec3(floor(place * 61.0)), fract(place * 61.0), 230u) : vec4(0.0);
    lit *= 1.0 + strength * (0.25 * min(lumps.w + 0.1, 0.0) + 0.35 * grains * min(fine.w, 0.0));
    return normalize(n - strength * (0.05 * lumps.xyz + 0.07 * grains * fine.xyz));
}

#endif
