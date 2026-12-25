#version 460
#extension GL_GOOGLE_include_directive : require
//
// Created by Claude Opus 5.5 on 2026-12-22.
//
// Fullscreen triangle at the far plane (z = 1): with LESS_OR_EQUAL it only fills pixels no geometry covered.

#include "scene_common.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
// homogeneous far-plane point (camera at the origin): linear in screen space, divided per fragment
layout (location = 0) out vec4 outFarPoint;

void main() {
    vec2 ndc = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0;
    gl_Position = vec4(ndc, 1.0, 1.0);
    outFarPoint = inverse(scene.viewProj) * vec4(ndc, 1.0, 1.0);
}
