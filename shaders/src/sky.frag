#version 460
#extension GL_GOOGLE_include_directive : require
//
// Created by Claude Opus 5.5 on 2026-12-22.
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
        outColor = vec4(vec3(0.004), 1.0);
        return;
    }
    vec3 sunDir = normalize(scene.sunDir.xyz);
    vec3 color = skyColorAt(dir, sunDir, cameraWorld(scene).y) + nightSky(dir, sunDir, cameraWorld(scene).y, scene.cameraFrac.w);
    if ((flags & CAMERA_IN_WATER) != 0u) {
        color = waterColor(cameraWorld(scene).y, sunDir); // the water column ends nowhere: fully fogged
    } else {
        // underground the sky shows only through openings; nothing reaches the far plane inside closed caves
        color = mix(color, caveHazeColor(cameraWorld(scene).y), smoothstep(4.0, 20.0, scene.params.y) *
                    (1.0 - smoothstep(0.2, 0.6, dir.y)));
    }
    outColor = vec4(color, 0.0); // alpha 0 marks the sky: present.frag measures the sun's visibility with it
}
