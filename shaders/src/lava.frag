#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-26.
//
// Mantle lava sea: slowly drifting dark crust plates over bright molten rock (emissive HDR, opaque).

#include "scene_common.glsl"
#include "density.glsl"

layout (push_constant) uniform Push { ScenePush scene; };

layout (location = 0) in vec3 inRelPos;
layout (location = 1) in vec3 inWorldPos;
layout (location = 0) out vec4 outColor;

void main() {
    vec2 xz = inWorldPos.xz;
    float t = scene.cameraFrac.w;
    vec2 flow = vec2(t * 0.6, t * 0.25);
    float plates = fbm(vec3((xz + flow) / 55.0, t * 0.01), 4, 71u);
    // mostly cooled crust; molten rock shows in the gaps between plates and as glowing seams
    float crust = smoothstep(-0.30, -0.12, plates);
    float seams = 1.0 - smoothstep(0.0, 0.05, abs(plates + 0.12));
    float heat = fbm(vec3((xz - flow * 0.5) / 9.0, t * 0.05), 3, 72u) * 0.5 + 0.5;
    vec3 molten = mix(vec3(1.0, 0.16, 0.02), vec3(1.0, 0.55, 0.12), heat) * 3.5;
    float cooled = smoothstep(-0.12, 0.35, plates); // crust far from a gap is colder and darker
    vec3 rock = mix(vec3(0.22, 0.05, 0.012), vec3(0.025, 0.018, 0.016), cooled);
    vec3 color = mix(molten, rock, crust) + vec3(1.0, 0.40, 0.08) * seams * 2.5;

    if ((cameraFlags(scene) & CAMERA_IN_ROCK) != 0u) {
        outColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    outColor = vec4(sceneFog(color, inRelPos, scene), 1.0);
}
