#version 460
#extension GL_GOOGLE_include_directive : require
//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-26.
//
// Placeholder gradient sky until the Hillaire atmosphere LUTs (M5).

#include "scene_common.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (location = 0) in vec4 inFarPoint;
layout (location = 0) out vec4 outColor;

void main() {
    vec3 dir = normalize(inFarPoint.xyz / inFarPoint.w);
    uint flags = cameraFlags(scene);
    if ((flags & CAMERA_IN_ROCK) != 0u) {
        outColor = vec4(vec3(0.0), 1.0);
        return;
    }
    SkyLight sky = SKY_LIGHT;
    vec3 color = skyColorAt(dir, sky, cameraWorld(scene).y) + nightSky(dir, sky, cameraWorld(scene).y, scene.cameraFrac.w);
    if ((flags & CAMERA_IN_WATER) != 0u) {
        color = waterGlow(dir, cameraWorld(scene).y, sky); // the water column ends nowhere: fully fogged
    }

    // alpha 0 marks the sky: present.frag measures the sun's visibility with it. Under water there is none
    outColor = vec4(color, (flags & CAMERA_IN_WATER) != 0u ? 1.0 : 0.0);
}
