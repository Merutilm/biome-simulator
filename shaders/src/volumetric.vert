#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.6 on 2026-12-26.
//
// Fullscreen triangle of the light shaft pass: fullscreen_ray.vert plus the strength of the forest air and the blizzard around the camera
// (the same for every pixel, so it is computed here and not per fragment).

#include "scene_common.glsl"
#include "density.glsl"
#include "climate.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
#include "clouds.glsl"
layout (location = 0) out vec2 outUV;
layout (location = 1) flat out mat4 outInvViewProj;
layout (location = 6) flat out float outBlizzard;
layout (location = 5) flat out float outForest; // tree cover x humidity at the camera (location 1 takes 4 slots)

void main() {
    vec2 ndc = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0;
    gl_Position = vec4(ndc, 0.0, 1.0);
    outUV = ndc * 0.5 + 0.5;
    outInvViewProj = inverse(scene.viewProj);
    // forests are kilometres wide: the biomes at the camera stand for the air around it
    vec3 cam = cameraWorld(scene);
    uint seed = uint(scene.cameraChunk.w);
    float camMountain;
    float camBase = baseHeight(cam.xz, seed, camMountain);
    BiomeSample bs = biomeSample(cam.xz, camBase, 1.0, seed);
    float treeCover = mix(TREE_COVER[bs.primary], TREE_COVER[bs.secondary], bs.blend);
    outForest = treeCover * (0.6 + 0.6 * bs.humidity);
    outBlizzard = blizzard(camBase, treeCover, bs.temperature, cam.y, normalize(scene.sunDir.xyz).y);
}
