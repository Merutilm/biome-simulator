//
// Created by Claude Opus 5.6 on 2026-12-26.
//
// Sunlight under water (UNDERWATER_DESIGN.md). Requires density.glsl (gradientNoise).

#ifndef UNDERWATER_GLSL
#define UNDERWATER_GLSL

/** Share of the light left at a depth below the surface (m): red goes first. */
vec3 waterAbsorption(float depth) {
    return exp(-max(depth, 0.0) / vec3(8.0, 30.0, 55.0));
}

/** How strongly the waves focus the sunlight at a place of the surface: a net of bright lines, about 1 on average. */
float waterRays(vec2 at, float t) {
    float a = gradientNoise(vec3(at * 0.55 + vec2(0.13, 0.09) * t, t * 0.35), 160u);
    float b = gradientNoise(vec3(at * 0.95 - vec2(0.10, 0.16) * t, t * 0.45), 161u);
    float line = 1.0 - min(abs(a + 0.6 * b) * 2.6, 1.0);
    return 0.45 + 2.6 * line * line * line;
}

/** Factor of the direct light at p below a water surface at `level`; blurred with the depth and the distance to the eye. */
float caustics(vec3 p, float level, vec3 lightDir, float t, float distance) {
    float depth = level - p.y;
    float sharp = smoothstep(0.0, 0.6, depth) * exp(-depth / 14.0) * (1.0 - smoothstep(50.0, 110.0, distance));
    if (sharp < 0.02) return 1.0;
    // back along the refracted light to where it entered
    vec2 along = lightDir.xz / 1.33;
    vec2 at = p.xz + along / sqrt(max(1.0 - dot(along, along), 0.2)) * depth;
    return mix(1.0, waterRays(at, t), sharp);
}

/** Snow that lies on the ice at a place, 0 .. 1. airT: temperature of the air at the level of the water */
float snowOnIce(vec2 xz, float airT) {
    return smoothstep(-0.2, 0.5, gradientNoise(vec3(xz * 0.02, 8.1), 88u) + 0.05 * (LAKE_FREEZES - airT));
}

/** Share of the light that ice under so much snow lets through. */
float iceLight(float snow) { return mix(0.5, 0.1, snow); }

#endif
