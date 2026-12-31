//
// Created by Claude Opus 5.5 on 2026-12-24.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// Macro wind field shared by grass and trees: gust patches (~55 m, with 17 m detail) travel downwind at 7 m/s
// over a slow 400 m swell, so waves of bending sweep visibly across meadows and canopies. The strength: src/terrain/Wind.hpp, too.

#ifndef WIND_GLSL
#define WIND_GLSL

const vec2 WIND_DIRECTION = vec2(0.8, 0.6);

/** 0 .. 1 for the corner (cell) of a lattice: integers, so that the gusts are the same at any distance from the origin. */
float windHash(ivec2 cell) {
    uint h = uint(cell.x) * 0x8da6b343u ^ uint(cell.y) * 0xcb1ab31fu;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return float(h >> 8) / 16777216.0;
}

float windNoise(vec2 p) {
    vec2 fl = floor(p), f = p - fl;
    ivec2 i = ivec2(fl);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(windHash(i), windHash(i + ivec2(1, 0)), u.x), mix(windHash(i + ivec2(0, 1)), windHash(i + ivec2(1, 1)), u.x), u.y);
}

// gust strength ~0.2 (lull) .. ~1.3 (gust front)
float windGust(vec2 worldXZ, float t) {
    vec2 q = worldXZ - WIND_DIRECTION * t * 7.0;
    float g = windNoise(q / 55.0) * 0.65 + windNoise(q / 17.0 + 3.7) * 0.35;
    float swell = windNoise((worldXZ - WIND_DIRECTION * t * 3.0) / 400.0 + 11.3);
    return 0.2 + smoothstep(0.3, 0.85, g) * (0.5 + 0.6 * swell) + 0.15 * swell;
}

/** Share of the gale, 0 .. 1, at a level of the weather (stormLevel): rain brings some wind, the storm all of it. */
float galeShare(float level) { return smoothstep(0.25, 1.0, level); }

/** windGust, in a gale (galeShare) two to five times as strong: short gusts that race over the land at 19 m/s. */
float windForce(vec2 worldXZ, float t, float gale) {
    float calm = windGust(worldXZ, t);
    if (gale <= 0.0) return calm;
    vec2 q = worldXZ - WIND_DIRECTION * t * 19.0;
    float g = windNoise(q / 38.0) * 0.6 + windNoise(q / 13.0 + 5.1) * 0.4;
    return mix(calm, 1.8 + 3.2 * smoothstep(0.25, 0.8, g), gale);
}

/** Way of a point height m above the root that the wind pushes by push m: along an arc, a stem does not get longer. */
vec3 windLean(float height, float push) {
    float ratio = push / max(height, 0.05);
    float upright = inversesqrt(1.0 + ratio * ratio);
    return vec3(WIND_DIRECTION * push * upright, height * (upright - 1.0)).xzy;
}

// s between the two moments whose difference gives the speed of a swaying point
const float FLOW_STEP = 1.0 / 60.0;

/** Speed over the picture (UV per s) of a point the wind moved from before (FLOW_STEP ago) to now, relative to the camera. */
vec2 windFlow(mat4 viewProj, vec3 before, vec3 now) {
    vec4 a = viewProj * vec4(before, 1.0), b = viewProj * vec4(now, 1.0);
    return min(a.w, b.w) < 0.1 ? vec2(0.0) : (b.xy / b.w - a.xy / a.w) * 0.5 / FLOW_STEP;
}

#endif
