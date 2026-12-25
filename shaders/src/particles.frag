#version 460
//
// Created by Claude Opus 5.5 on 2026-12-23.
//
// Mote: soft round spot (gaussian), additive.

layout (location = 0) in vec2 inCorner;
layout (location = 1) in vec3 inColor;
layout (location = 0) out vec4 outColor;

void main() {
    float r2 = dot(inCorner, inCorner);
    if (r2 > 1.0) discard;
    outColor = vec4(inColor * exp(-r2 * 3.0) * 1.6, 0.0);
}
