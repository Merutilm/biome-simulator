#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-27.
// Modified by Claude Opus 5.6 on 2026-12-29.
//
// Fullscreen triangle of the light shaft pass: fullscreen_ray.vert plus the strength of the forest air and the blizzard around the camera
// (the same for every pixel, so it is computed here and not per fragment).

#include "scene_common.glsl"
#include "density.glsl"
#include "climate.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
#define SURFACE_BINDING 2
#include "clouds.glsl"
layout (location = 0) out vec2 outUV;
layout (location = 1) flat out mat4 outInvViewProj;
layout (location = 6) flat out float outBlizzard;
layout (location = 7) flat out float outRainbow; // 0 .. 1: sun and air for a rainbow at the camera
layout (location = 5) flat out float outForest; // tree cover x humidity at the camera (location 1 takes 4 slots)

void main() {
    vec2 ndc = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0;
    gl_Position = vec4(ndc, 0.0, 1.0);
    outUV = ndc * 0.5 + 0.5;
    outInvViewProj = inverse(scene.viewProj);
    // forests are kilometres wide: the biomes at the camera stand for the air around it
    vec3 cam = cameraWorld(scene);
    SurfaceSample column = surfaceAt(cam.xz);
    BiomeSample bs = biomeSample(column.height, 1.0, column.temperature, column.humidity, column.zone, column.water);
    float treeCover = mix(TREE_COVER[bs.primary], TREE_COVER[bs.secondary], bs.blend);
    outForest = treeCover * (0.6 + 0.6 * bs.humidity);

    // height of the camera in the layer of the clouds
    float above = cloudSpace(cam).y;
    outBlizzard = blizzard(column.height, treeCover, bs.temperature, above, normalize(scene.sunDir.xyz).y);
    // the sun has to shine on the viewer (no full overcast) and stand low enough for the bow to rise above the horizon
    float rain = rainAt(cam.xz).y;
    float sunY = normalize(scene.sunDir.xyz).y;
    outRainbow = (1.0 - rain) * smoothstep(0.0, 0.08, sunY) * (1.0 - smoothstep(0.62, 0.68, sunY)) *
                 smoothstep(1.0, 4.0, bs.temperature) * (1.0 - smoothstep(CLOUD_BOTTOM * 0.8, CLOUD_BOTTOM, above)) *
                 (1.0 - smoothstep(1.0, 4.0, scene.params.y));
}
