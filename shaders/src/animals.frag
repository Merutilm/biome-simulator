#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
#extension GL_EXT_ray_query : require
//
// Created by Claude Opus 5.6 on 2026-12-28.
//
// Feathers, scales and the wings of insects in the light of the sun, with the shadows of the land and the plants on them.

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

// AnimalKind
const uint BUTTERFLY = 2u;
const uint BEE = 3u;
const uint DRAGONFLY = 4u;
const uint MOTH = 5u;

/** Colour of a wing or of a body. at: place on the insect with its wings flat, reach: 0 .. 1 on a wing, < 0: body; under: seen from below */
vec3 insectColour(uint kind, uint pattern, vec2 at, float reach, bool under) {
    float x = abs(at.x);
    if (kind == BEE) {
        // honeybee, bumblebee
        bool honey = pattern == 0u;
        float ring = smoothstep(-0.2, 0.3, sin(at.y * 62.0 + 1.0));
        vec3 back = honey ? mix(vec3(0.030, 0.018, 0.010), vec3(0.30, 0.16, 0.045), ring) : mix(vec3(0.012, 0.010, 0.009), vec3(0.42, 0.27, 0.03), step(-0.14, at.y) - step(-0.04, at.y));
        if (!honey) back = mix(back, vec3(0.50, 0.47, 0.42), 1.0 - smoothstep(-0.36, -0.32, at.y));
        vec3 chest = honey ? vec3(0.17, 0.10, 0.045) : mix(vec3(0.014, 0.012, 0.010), vec3(0.42, 0.27, 0.03), smoothstep(0.15, 0.19, at.y));
        return mix(mix(back, chest, step(0.02, at.y)), vec3(0.018, 0.015, 0.013), step(0.30, at.y));
    }
    if (kind == DRAGONFLY) {
        vec3 own = pattern == 0u ? vec3(0.050, 0.24, 0.46) : pattern == 1u ? vec3(0.16, 0.24, 0.045) : vec3(0.46, 0.070, 0.022);
        float joints = smoothstep(0.55, 0.9, sin(at.y * 85.0)) * (1.0 - smoothstep(-0.10, -0.05, at.y));

        // dark stripes on the chest, large brown eyes
        float chest = step(0.0, at.y) * step(at.y, 0.235) * (0.35 + 0.5 * smoothstep(0.2, 0.7, sin(at.y * 60.0 + 25.0 * x)));
        return at.y > 0.255 ? mix(vec3(0.055, 0.032, 0.018), own, 0.25) : mix(own, vec3(0.012), max(0.85 * joints, chest));
    }
    if (reach < 0.0) return kind == MOTH ? vec3(0.20, 0.165, 0.125) : vec3(0.030, 0.024, 0.018);

    // of the wings: veins run from the root to the edge
    bool hind = at.y < 0.02 - 0.12 * x;
    float angle = atan(at.y - (hind ? 0.03 : 0.075), max(x - 0.01, 1e-3));
    float veins = smoothstep(0.80, 0.98, abs(sin(angle * (hind ? 7.0 : 11.0)))) * smoothstep(0.25, 0.5, reach);
    if (kind == MOTH) {
        // wavy bands of a dusty brown
        float bands = 0.5 + 0.5 * sin(reach * 21.0 + 2.0 * sin(angle * 9.0) + float(pattern) * 2.0);
        vec3 pale = pattern == 0u ? vec3(0.34, 0.29, 0.22) : pattern == 1u ? vec3(0.23, 0.18, 0.13) : vec3(0.42, 0.40, 0.35);
        return pale * mix(0.55, 1.0, bands) * (1.0 - 0.25 * veins);
    }
    float rim = smoothstep(0.80, 0.90, reach), tip = hind ? 0.0 : smoothstep(0.36, 0.42, x + 0.45 * (at.y - 0.18));
    float spot = 1.0 - smoothstep(0.022, 0.032, length(vec2(x, at.y) - (hind ? vec2(0.27, -0.17) : vec2(0.30, 0.11))));
    vec3 colour;
    if (pattern == 0u) {
        colour = mix(vec3(0.62, 0.61, 0.54), vec3(0.045, 0.042, 0.040), max(0.85 * tip, 0.8 * spot));
        if (under) colour = mix(vec3(0.50, 0.49, 0.30), vec3(0.24, 0.26, 0.15), 0.5 * veins);
    } else if (pattern == 1u) {
        colour = mix(vec3(0.55, 0.50, 0.10), vec3(0.46, 0.20, 0.03), 0.7 * spot) * (1.0 - 0.18 * veins);
    } else if (pattern == 2u) {
        colour = mix(vec3(0.10, 0.17, 0.44), vec3(0.030, 0.030, 0.050), smoothstep(0.80, 0.86, reach) * (1.0 - smoothstep(0.93, 0.95, reach)));
        colour = mix(colour, vec3(0.50), smoothstep(0.94, 0.97, reach));
        float eyes = smoothstep(0.75, 0.95, sin(angle * 10.0) * sin(reach * 17.0));
        if (under) colour = mix(vec3(0.33, 0.30, 0.25), vec3(0.035), eyes);
    } else if (pattern == 3u) {
        float bars = hind ? 0.0 : smoothstep(0.55, 0.75, sin(x * 34.0 + 0.6)) * smoothstep(0.05, 0.14, at.y);
        colour = mix(vec3(0.48, 0.155, 0.022), vec3(0.020, 0.015, 0.012), max(max(rim, bars), 0.55 * veins));
        colour = mix(colour, vec3(0.45, 0.44, 0.40), smoothstep(0.86, 0.90, reach) * (1.0 - smoothstep(0.93, 0.96, reach)) * smoothstep(0.2, 0.6, sin(angle * 22.0)));
        if (under) colour = mix(vec3(0.17, 0.115, 0.065), vec3(0.045, 0.030, 0.020), max(rim, 0.6 * veins));
    } else {
        colour = mix(vec3(0.095, 0.058, 0.030), vec3(0.36, 0.15, 0.035), (1.0 - smoothstep(0.05, 0.09, length(vec2(x, at.y) - vec2(0.31, 0.10)))) * (hind ? 0.0 : 1.0));
        colour = mix(colour, vec3(0.010), spot);
        if (under) colour = mix(vec3(0.21, 0.145, 0.085), vec3(0.090, 0.060, 0.035), smoothstep(0.35, 0.5, reach) - smoothstep(0.62, 0.7, reach));
    }
    return colour;
}

void main() {
    outFlow = inFlow;
    float distance = length(inRelPos);
    vec3 v = -inRelPos / max(distance, 1e-3), p = inRelPos + cameraWorld(scene);
    vec3 n = normalize(inNormal);

    // a little more: it is interpolated
    uint kind = uint(inBody.w + 0.005);
    bool fish = kind == 1u, insect = kind >= BUTTERFLY, wing = insect && inBody.y > 0.5, clear = wing && (kind == BEE || kind == DRAGONFLY);
    float reach = inBody.y - 1.0, spread = 0.0, edge = 0.0, glint = 0.0;
    if (clear) {
        // glass between dark threads: most of it is not there, and the eye sees the mean of the frames
        float ray = atan(inBody.z - 0.1, abs(inBody.x)) * 24.0;
        edge = max(smoothstep(0.86, 0.94, reach), smoothstep(0.75, 0.95, abs(sin(ray))));
        spread = kind == BEE ? 0.17 : mix(0.16, 0.55, edge);

        // the fields between the threads are bent: now this one, now that one shines in the sun
        vec3 field = normalize(n + 0.14 * vec3(sin(floor(ray / 3.14159) * 2.4), 0.0, cos(floor(ray / 3.14159) * 3.9 + floor(reach * 7.0))));
        glint = KEY_ON ? pow(abs(dot(field, normalize(v + KEY_DIR))), 60.0) : 0.0;
        spread = mix(spread, 0.85, glint);
        if (interleavedGradientNoise(gl_FragCoord.xy, mod(floor(scene.cameraFrac.w * 60.0), 64.0)) > spread) discard;
    }

    // flat wings and fins are seen from both sides
    if (dot(n, v) < 0.0) n = -n;
    vec3 albedo = inColor;
    float roughness = fish ? 0.35 : 0.8;
    if (insect) {
        albedo = insectColour(kind, uint(fract(inBody.w) * 8.0), inBody.xz, wing ? reach : -1.0, dot(inNormal, v) < 0.0);
        if (clear) albedo = mix(vec3(0.42, 0.43, 0.40), vec3(0.055, 0.045, 0.035), edge);
        roughness = clear ? 0.25 : kind == DRAGONFLY ? 0.35 : 0.8;
    } else if (distance < 60.0) {
        // rows of feathers and scales
        float rows = gradientNoise(inBody.xyz * vec3(30.0, 30.0, 45.0), 303u);
        albedo *= 1.0 + 0.35 * rows;
        n = normalize(n + 0.1 * rows * vec3(0.5, 0.3, -0.4));
    }
    vec3 sunDir = KEY_DIR;
    float ndl = clamp((dot(n, sunDir) + 0.15) / 1.15, 0.0, 1.0);

    // light through the feathers
    float through = fish || insect && !wing ? 0.0 : (insect ? 0.55 : 0.25) * max(-dot(n, sunDir), 0.0);
    float visibility = 0.0;
    if (max(ndl, through) > 0.0 && KEY_ON) {
        visibility = (cameraFlags(scene) & RENDER_NO_SHADOWS) == 0u ? sunVisibility(inRelPos, n, sunDir) : 1.0;
        visibility *= distantShadow(p, sunDir);
    }
    vec3 absorbed = fish ? waterAbsorption(SEA_LEVEL - p.y) : vec3(1.0);
    if (fish && visibility > 0.0) visibility *= caustics(p, SEA_LEVEL, sunDir, scene.cameraFrac.w, distance);
    vec3 sun = KEY_COLOR * visibility * absorbed;
    vec3 color = albedo * (sun * (ndl + through) + ambientIrradiance(inRelPos, n, n, 0.0) * absorbed);
    color += sun * ndl * ggxSpecular(n, v, sunDir, roughness, vec3(fish ? 0.12 : 0.03)) * (fish ? 1.0 : 0.4);
    color += sun * glint * vec3(0.9, 1.0, 0.95);
    color += headlampLight(inRelPos, inRelPos, n, n, v, albedo, roughness, vec3(0.04), 0.0) * absorbed;
    if (fish) color = submergedView(color, inRelPos, p, absorbed, scene);
    outColor = vec4(sceneFog(color, inRelPos, scene), 1.0);
}
