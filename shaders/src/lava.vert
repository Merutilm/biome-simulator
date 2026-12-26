#version 460
#extension GL_GOOGLE_include_directive : require
//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-26.
//
// Mantle lava sea quad (LAVA_LEVEL) centred on the camera (camera-relative), sized to cover the view distance.

#include "scene_common.glsl"

layout (push_constant) uniform Push { ScenePush scene; };

layout (location = 0) out vec3 outRelPos;
layout (location = 1) out vec3 outWorldPos;

const vec2 CORNERS[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));

void main() {
    float radius = viewDistance(scene) * 1.5;
    vec3 cam = cameraWorld(scene);
    vec2 c = CORNERS[gl_VertexIndex] * radius;
    vec3 rel = vec3(c.x, LAVA_LEVEL - cam.y, c.y);
    outRelPos = rel;
    outWorldPos = rel + cam;
    gl_Position = scene.viewProj * vec4(rel, 1.0);
}
