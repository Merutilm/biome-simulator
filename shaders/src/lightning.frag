#version 460
//
// Created by Claude Opus 5.6 on 2026-12-28.
//
// A thin white core in a violet glow, added to the scene.

layout (location = 0) in float inAcross;
layout (location = 1) in vec3 inColor;
layout (location = 0) out vec4 outColor;

void main() {
    float x = inAcross * inAcross;
    float core = exp(-60.0 * x), glow = 0.10 * (1.0 - x) * (1.0 - x);
    outColor = vec4(inColor * (core + glow * vec3(0.70, 0.62, 1.0)), 0.0);
}
