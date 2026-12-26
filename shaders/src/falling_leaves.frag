#version 460
//
// Created by Claude Opus 5.6 on 2026-12-26.
//
// Petal or leaf: pointed oval, darker along the midrib.

layout (location = 0) in vec2 inCorner;
layout (location = 1) in vec3 inColor;
layout (location = 0) out vec4 outColor;

void main() {
    float halfWidth = 1.0 - inCorner.y * inCorner.y;
    if (abs(inCorner.x) > halfWidth) discard;
    outColor = vec4(inColor * mix(0.8, 1.0, smoothstep(0.0, 0.15, abs(inCorner.x))), 1.0);
}
