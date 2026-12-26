#version 460
#extension GL_GOOGLE_include_directive : require
//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-27.
//
// Fullscreen triangle for the light shaft pass: uv (depth lookup) and the inverse camera-relative view-projection
// (computed once per vertex instead of per fragment).

#include "scene_common.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (location = 0) out vec2 outUV;
layout (location = 1) flat out mat4 outInvViewProj;
layout (location = 5) flat out uint outFrameSlot; // frame in flight, the first instance of the draw

void main() {
    vec2 ndc = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0;
    gl_Position = vec4(ndc, 0.0, 1.0);
    outUV = ndc * 0.5 + 0.5;
    outInvViewProj = inverse(scene.viewProj);
    outFrameSlot = uint(gl_InstanceIndex);
}
