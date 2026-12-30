#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
#extension GL_EXT_ray_query : require
//
// Created by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//
// Fur, bristles, wool and wrinkled skin in the light of the sun, with the shadows of the land and the plants on them.

#include "scene_common.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (set = 0, binding = 2) uniform accelerationStructureEXT tlas;
#define MAT_BINDING 3
#define GI_BINDING 5
#define SURFACE_BINDING 6

#include "terrain_shading.glsl"

layout (location = 0) in vec3 inRelPos;
layout (location = 1) in vec3 inNormal;
layout (location = 2) in vec4 inColor;
layout (location = 3) in vec4 inBody;
layout (location = 4) in vec2 inFlow;
layout (location = 5) flat in uvec2 inKind;

layout (location = 0) out vec4 outColor;
layout (location = 1) out vec2 outFlow; // MF_FLOW

// CoatPlan::pattern
const uint GIRAFFE = 1u;
const uint WRINKLES = 2u;
const uint BRISTLES = 3u;
const uint WOOL = 4u;

// of a fawn or an axis deer, mammals.vert
const uint SPOTS = 5u;

/** 0 on a patch .. 1 on the light lines between the patches of a giraffe. body: m at rest */
float giraffeLines(vec3 body, uint seed) {
    // smaller ones toward the head and on the legs
    float size = mix(0.24, 0.15, smoothstep(2.6, 3.8, body.y)) * mix(0.62, 1.0, smoothstep(1.2, 1.9, body.y));
    vec3 p = body / 0.24;

    // the grid itself never changes its size: only the lines get wider
    ivec3 cell = ivec3(floor(p));
    vec3 inside = p - vec3(cell);
    float nearest = 9.0, second = 9.0;
    [[dont_unroll]] for (int i = 0; i < 27; ++i) {
        ivec3 k = ivec3(i % 3, (i / 3) % 3, i / 9) - 1;
        uint dice = hashLattice(cell + k, seed);
        vec3 at = vec3(k) + 0.12 + 0.76 * vec3(dice & 1023u, (dice >> 10) & 1023u, (dice >> 20) & 1023u) / 1023.0 - inside;
        float away = length(at);
        second = min(second, max(nearest, away));
        nearest = min(nearest, away);
    }
    float wide = 0.10 * 0.24 / size;
    return 1.0 - smoothstep(0.6 * wide, 1.5 * wide, second - nearest);
}

/** 0 .. 1 inside a white spot on the back or the flanks of a deer. body: m at rest */
float whiteSpots(vec3 body, uint seed) {
    const float APART = 0.085;

    // each side has its own ones
    vec2 p = vec2(body.z, body.y) / APART;
    ivec2 cell = ivec2(floor(p));
    float spot = 0.0;
    [[dont_unroll]] for (int i = 0; i < 9; ++i) {
        ivec2 k = cell + ivec2(i % 3, i / 3) - 1;
        uint dice = hashLattice(ivec3(k, body.x > 0.0 ? 1 : 0), seed);
        vec2 at = vec2(k) + 0.25 + 0.5 * vec2(dice & 1023u, (dice >> 10) & 1023u) / 1023.0;
        float size = 0.13 + 0.10 * float(dice >> 24) / 255.0;
        spot = max(spot, 1.0 - smoothstep(0.65 * size, 1.15 * size, length(p - at)));
    }
    return spot * smoothstep(0.78, 0.90, body.y) * (1.0 - smoothstep(0.42, 0.60, body.z));
}

void main() {
    outFlow = inFlow;
    float distance = length(inRelPos);
    vec3 v = -inRelPos / max(distance, 1e-3), p = inRelPos + cameraWorld(scene), body = inBody.xyz;
    vec3 n = normalize(inNormal);
    float fur = inColor.a, sky = inBody.w, roughness = mix(0.30, 0.85, fur);
    uint pattern = inKind.x, seed = 401u + (inKind.y >> 6);
    bool skin = pattern == WRINKLES;
    vec3 albedo = inColor.rgb;

    // the thin edge of an ear is seen from behind, too
    if (dot(n, v) < -0.2) n = -n;
    if (pattern == GIRAFFE && fur > 0.5) {
        const vec3 LIGHT = vec3(0.60, 0.46, 0.29), DARK = vec3(0.235, 0.088, 0.026);
        float marked = smoothstep(1.02, 1.45, body.y) * (1.0 - smoothstep(1.62, 1.95, body.z)) * smoothstep(-1.02, -0.93, body.z);
        float line = distance < 260.0 ? giraffeLines(body, seed) : 0.3;
        vec3 patches = mix(DARK * (0.8 + 0.4 * smoothstep(1.4, 3.0, body.y)), LIGHT, line);
        albedo = mix(albedo, patches, marked * fur);
    }

    if (pattern == SPOTS && fur > 0.5) {
        // from afar they melt into a paler coat
        float spots = mix(whiteSpots(body, seed), 0.12, smoothstep(45.0, 90.0, distance));
        albedo = mix(albedo, vec3(0.62, 0.56, 0.46), 0.85 * spots * fur);
    }

    // the grading of the picture makes warm fur glow like an orange
    albedo = mix(vec3(dot(albedo, vec3(0.30, 0.59, 0.11))), albedo, mix(1.0, pattern == GIRAFFE ? 0.85 : 0.70, fur));
    if (distance < 60.0 && fur > 0.0) {
        float fades = 1.0 - smoothstep(30.0, 60.0, distance);
        float strands, broad = gradientNoise(body * 9.0, 302u);
        if (skin) {
            // folds across the body and the trunk
            strands = 0.35 - 0.9 * abs(gradientNoise(body * vec3(5.0, 17.0, 10.0), 304u)) - 0.5 * abs(gradientNoise(body * vec3(20.0, 46.0, 30.0), 305u));
        } else if (pattern == BRISTLES) {
            strands = 1.5 * gradientNoise(body * vec3(120.0, 34.0, 60.0), 306u);
        } else if (pattern == WOOL) {
            strands = 0.8 * gradientNoise(body * 26.0, 307u) + 0.7 * gradientNoise(body * 70.0, 308u);
        } else {
            strands = gradientNoise(body * vec3(80.0, 60.0, 24.0), 301u);
        }
        float relief = (strands + 0.4 * broad) * fades * fur;
        albedo *= 1.0 + (skin ? 0.22 : pattern == GIRAFFE ? 0.18 : 0.32) * relief;
        n = normalize(n + (skin ? 0.16 : 0.22) * relief * vec3(0.5, 0.3, -0.4));
    }
    vec3 sunDir = KEY_DIR;

    // light goes a little around the edge of the fur
    float soft = 0.18 * fur, ndl = clamp((dot(n, sunDir) + soft) / (1.0 + soft), 0.0, 1.0);
    float visibility = 0.0;
    if (ndl > 0.0 && KEY_ON) {
        visibility = (cameraFlags(scene) & RENDER_NO_SHADOWS) == 0u ? sunVisibility(inRelPos, n, sunDir) : 1.0;
        visibility *= distantShadow(p, sunDir) * mix(0.55, 1.0, sky);
    }
    vec3 sun = KEY_COLOR * visibility;

    // fur catches the light of the sky from all around and passes it from hair to hair: its shaded side is not black
    vec3 open = normalize(n + vec3(0.0, 0.6 * fur, 0.0));
    vec3 ambient = ambientIrradiance(inRelPos, open, open, 0.0) * sky * (1.0 + 0.7 * fur);
    vec3 color = albedo * (sun * ndl + ambient);
    color += sun * ndl * ggxSpecular(n, v, sunDir, roughness, vec3(0.03)) * mix(1.0, 0.45, fur);

    // the rim of the fur glows against the light
    if (!skin) color += albedo * sun * 0.6 * fur * pow(1.0 - max(dot(n, v), 0.0), 3.0) * max(-dot(v, sunDir), 0.0);
    color += headlampLight(inRelPos, inRelPos, n, n, v, albedo, roughness, vec3(0.04), 0.0);
    outColor = vec4(sceneFog(color, inRelPos, scene), 1.0);
}
