//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// List of the thin things in the air, mirrors WispBuffer.hpp. Includers define WISP_BINDING (set 0).

#ifndef WISPS_GLSL
#define WISPS_GLSL

struct Wisp {
    // w: 0 breath, 1 + 63 * how wet with dew web
    ivec4 chunk;

    // m from the corner of its chunk, w: radius (m)
    vec4 place;

    // web: unit vector in its plane; w: how much there is of it
    vec4 across;

    // web: unit vector in its plane; w: its dice, 0 .. 1
    vec4 up;
};
layout (std430, set = 0, binding = WISP_BINDING) readonly buffer Wisps { Wisp wisps[]; };

#endif
