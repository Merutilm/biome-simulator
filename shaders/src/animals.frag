#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
#extension GL_EXT_ray_query : require
//
// Created by Claude Opus 5.6 on 2026-12-28.
//
// Fur, feathers and scales in the light of the sun, with the shadows of the land and the plants on them.

#include "scene_common.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (set = 0, binding = 2) uniform accelerationStructureEXT tlas;
#define MAT_BINDING 3
#define GI_BINDING 5
#define SURFACE_BINDING 6

#include "terrain_shading.glsl"

layout (location = 0) in vec3 inRelPos;
layout (location = 1) in vec3 inNormal;
layout (location = 2) in vec3 inColor;
layout (location = 3) in vec4 inBody;
layout (location = 4) in vec2 inFlow;

layout (location = 0) out vec4 outColor;
layout (location = 1) out vec2 outFlow; // MF_FLOW

void main() {
    outFlow = inFlow;
    float distance = length(inRelPos);
    vec3 v = -inRelPos / max(distance, 1e-3), p = inRelPos + cameraWorld(scene);
    vec3 n = normalize(inNormal);
    bool deer = inBody.w < 0.5, fish = inBody.w > 1.5;

    // flat wings and fins are seen from both sides
    if (dot(n, v) < 0.0 && !deer) n = -n;
    vec3 albedo = inColor;
    float roughness = fish ? 0.35 : 0.8;
    if (distance < 60.0) {
        // tufts of fur, rows of scales
        float tufts = deer ? gradientNoise(inBody.xyz * vec3(45.0, 45.0, 16.0), 301u) + 0.6 * gradientNoise(inBody.xyz * 9.0, 302u)
                           : gradientNoise(inBody.xyz * vec3(30.0, 30.0, 45.0), 303u);
        albedo *= 1.0 + 0.35 * tufts;
        n = normalize(n + (deer ? 0.25 : 0.1) * tufts * vec3(0.5, 0.3, -0.4));
    }
    vec3 sunDir = KEY_DIR;
    float ndl = clamp((dot(n, sunDir) + 0.15) / 1.15, 0.0, 1.0);

    // light through the feathers
    float through = inBody.w > 0.5 && !fish ? 0.25 * max(-dot(n, sunDir), 0.0) : 0.0;
    float visibility = 0.0;
    if (max(ndl, through) > 0.0 && KEY_ON) {
        visibility = (cameraFlags(scene) & RENDER_NO_SHADOWS) == 0u ? sunVisibility(inRelPos, n, sunDir) : 1.0;
        visibility *= cloudShadow(p, sunDir);
    }
    vec3 absorbed = fish ? waterAbsorption(SEA_LEVEL - p.y) : vec3(1.0);
    if (fish && visibility > 0.0) visibility *= caustics(p, SEA_LEVEL, sunDir, scene.cameraFrac.w, distance);
    vec3 sun = KEY_COLOR * visibility * absorbed;
    vec3 color = albedo * (sun * (ndl + through) + ambientIrradiance(inRelPos, n, n, 0.0) * absorbed);
    color += sun * ndl * ggxSpecular(n, v, sunDir, roughness, vec3(fish ? 0.12 : 0.03)) * (fish ? 1.0 : 0.4);

    // the rim of the fur glows against the light
    if (deer) color += albedo * sun * 0.6 * pow(1.0 - max(dot(n, v), 0.0), 3.0) * max(-dot(v, sunDir), 0.0);
    color += headlampLight(inRelPos, inRelPos, n, n, v, albedo, roughness, vec3(0.04), 0.0) * absorbed;
    if (fish) color = submergedView(color, inRelPos, p, absorbed, scene);
    outColor = vec4(sceneFog(color, inRelPos, scene), 1.0);
}
