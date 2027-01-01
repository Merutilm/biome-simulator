//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// List of the thin things in the air, mirrors WispBuffer.hpp, and the form of a web. Includers define WISP_BINDING (set 0) for
// the list, and include wind.glsl before.

#ifndef WISPS_GLSL
#define WISPS_GLSL

// threads that hold a web, and how much higher than its hub the middle of its frame lies (radii of the spiral)
const int WEB_HOLDS = 5;
const float WEB_SAG = 0.05;

/** 0 .. 1 of a number and the dice of the web. */
float lot(float n, float dice) { return windHash(floatBitsToInt(vec2(n * 0.731 + 3.7, dice * 91.7 + 1.3))); }

/** Corner k of the frame of a web, where one of the threads that hold it begins, in radii of the spiral. */
vec2 webCorner(int k, float dice) {
    float angle = (float(k) + 0.62 * (lot(float(k), dice) - 0.5)) / float(WEB_HOLDS) * 6.2831853;
    return vec2(cos(angle), sin(angle)) * (1.12 + 0.16 * lot(float(k) + 9.0, dice));
}

#ifdef WISP_BINDING
struct Wisp {
    // w: 0 breath, 1 + 63 * how wet with dew web
    ivec4 chunk;

    // m from the corner of its chunk, w: radius (m)
    vec4 place;

    // web: unit vector in its plane; w: how much there is of it
    vec4 across;

    // web: unit vector in its plane; w: its dice, 0 .. 1
    vec4 up;

    // web: where the threads end that hold it, in radii from the hub, two in one; (0, 0): there is none. w of the last: 0 if that is not known
    vec4 ends[3];
};
layout (std430, set = 0, binding = WISP_BINDING) readonly buffer Wisps { Wisp wisps[]; };
#endif

#endif
