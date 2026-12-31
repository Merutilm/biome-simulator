#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Depth pass of the cushions of snow (vegetation.vert): tears their rim, as far as one can see it. Not in leaf_depth.frag,
// every leaf of every forest would pay for it.

#include "scene_common.glsl"
#include "density.glsl"

layout (location = 0) in vec3 inRelPos;
layout (location = 2) in vec3 inAlbedo; // the place on the host (m)
layout (location = 5) in vec2 inUv;     // x: thickness (m)

void main() {
    float away = length(inRelPos);
    if (away < 14.0) {
        float torn = 0.6 + 1.6 * gradientNoise(inAlbedo * 17.0, 229u) + 0.8 * gradientNoise(inAlbedo * 61.0, 230u);
        if (inUv.x < 0.024 * torn * (1.0 - smoothstep(8.0, 14.0, away))) discard;
    }
}
