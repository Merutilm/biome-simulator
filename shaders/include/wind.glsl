//
// Created by Claude Opus 5.5 on 2026-12-24.
//
// Macro wind field shared by grass and trees: gust patches (~55 m, with 17 m detail) travel downwind at 7 m/s
// over a slow 400 m swell, so waves of bending sweep visibly across meadows and canopies.

#ifndef WIND_GLSL
#define WIND_GLSL

const vec2 WIND_DIRECTION = vec2(0.8, 0.6);

float windHash(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float windNoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(windHash(i), windHash(i + vec2(1, 0)), u.x), mix(windHash(i + vec2(0, 1)), windHash(i + vec2(1, 1)), u.x), u.y);
}

// gust strength ~0.2 (lull) .. ~1.3 (gust front)
float windGust(vec2 worldXZ, float t) {
    vec2 q = worldXZ - WIND_DIRECTION * t * 7.0;
    float g = windNoise(q / 55.0) * 0.65 + windNoise(q / 17.0 + 3.7) * 0.35;
    float swell = windNoise((worldXZ - WIND_DIRECTION * t * 3.0) / 400.0 + 11.3);
    return 0.2 + smoothstep(0.3, 0.85, g) * (0.5 + 0.6 * swell) + 0.15 * swell;
}

#endif
