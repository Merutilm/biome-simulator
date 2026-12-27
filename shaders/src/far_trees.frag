#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
#extension GL_EXT_ray_query : require
//
// Created by Claude Opus 5.5 on 2026-12-24.
// Modified by Claude Opus 5.6 on 2026-12-26.
//
// Far tree impostor: a procedural silhouette (conifer cone with tiers, broadleaf crown, wide flat canopy; clumps of
// several crowns beyond band 0) with leafy noise edges, a pseudo-volumetric normal (sphere / cone around the
// trunk axis, facing the camera), wrapped sun light with a ray-traced terrain shadow (mountain shadows in the
// evening), cloud shadow, sky ambient darkening towards the bottom, aerial perspective like everything else.

#include "scene_common.glsl"
#include "density.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (set = 0, binding = 0) uniform accelerationStructureEXT tlas;

#define SURFACE_BINDING 1
#include "clouds.glsl"
#include "climate.glsl"

layout (location = 0) in vec3 inRelPos;
layout (location = 1) in vec2 inUV;
layout (location = 2) flat in uvec4 inInfo;
layout (location = 3) flat in vec3 inRight;
layout (location = 4) flat in vec3 inToCam;
layout (location = 0) out vec4 outColor;

float rand(uint h, uint k) { return float((h >> k) & 255u) / 255.0; }

// signed coverage (> 0 inside) and the local normal (x across, y up, z towards the camera)
float crown(vec2 uv, uint form, vec2 centre, vec2 size, out vec3 n) {
    vec2 q = (uv - centre) / size;
    if (form == 1u) { // conifer: cone with drooping tiers, apex at the top
        float v = clamp((uv.y - centre.y + size.y) / (2.0 * size.y), 0.0, 1.0); // 0 bottom .. 1 apex
        float tier = fract(v * 7.0);
        float r = (1.0 - v) * (0.85 + 0.25 * tier);
        float cover = r - abs(q.x);
        n = normalize(vec3(q.x / max(r, 0.05), 0.45 + 0.3 * tier, sqrt(max(1.0 - (q.x * q.x) / max(r * r, 1e-3), 0.0))));
        return min(cover, min(v, 1.0 - v + 0.02) * 4.0);
    }
    float r2 = dot(q, q);
    n = normalize(vec3(q.x, q.y + 0.25, sqrt(max(1.0 - r2, 0.0))));
    return 1.0 - sqrt(r2);
}

void main() {
    uint form = inInfo.x, h = inInfo.y, biome = inInfo.z;
    float clump = float(inInfo.w);
    vec2 uv = vec2(inUV.x, inUV.y);
    // leafy breakup: the silhouette edge is noise-eroded (scale relative to the impostor)
    float leaf = gradientNoise(vec3(uv * vec2(7.0, 9.0), float(h & 63u)), 140u) * 0.5 +
                 gradientNoise(vec3(uv * vec2(17.0, 21.0), float(h & 63u) + 3.0), 141u) * 0.25;

    vec3 n = vec3(0.0, 0.0, 1.0);
    float cover = -1.0;
    float trunk = -1.0;
    if (form == 1u) {
        vec3 nc;
        cover = crown(uv, 1u, vec2(0.0, 0.58), vec2(1.0, 0.44), nc);
        n = nc;
        trunk = 0.06 - abs(uv.x);
        if (uv.y > 0.2) trunk = -1.0;
    } else {
        // 1 crown, or up to 4 overlapping crowns for a clump
        int crowns = clump > 12.0 ? 9 : clump > 2.5 ? 5 : clump > 1.5 ? 2 : 1;
        for (int i = 0; i < crowns; ++i) {
            uint hi = h * (uint(i) * 2654435761u + 1u);
            vec2 centre = crowns == 1 ? vec2(0.0, form == 2u ? 0.78 : 0.62)
                                      : vec2((rand(hi, 3u) - 0.5) * 1.1, (form == 2u ? 0.7 : 0.5) + rand(hi, 11u) * 0.3);
            vec2 size = form == 2u ? vec2(0.95, 0.2) : vec2(0.9, 0.36);
            if (crowns > 1) size *= vec2(crowns > 5 ? 0.38 : 0.52, 0.85) * (0.8 + 0.4 * rand(hi, 19u));
            vec3 nc;
            float c = crown(uv, form, centre, size, nc);
            if (c > cover) {
                cover = c;
                n = nc;
            }
        }
        trunk = (form == 2u ? 0.04 : 0.07) - abs(uv.x);
        if (uv.y > (form == 2u ? 0.66 : 0.4)) trunk = -1.0;
        if (crowns > 1) trunk = -1.0;
    }
    cover += (leaf - 0.1) * 0.35;
    bool isTrunk = cover <= 0.0 && trunk > 0.0;
    if (cover <= 0.0 && !isTrunk) discard;

    vec3 sunDir = KEY_DIR; // the moon at night
    vec3 cam = cameraWorld(scene);
    vec3 p = inRelPos + cam;

    // the card stands upright, the crown on it is a volume: from above one sees its sunlit top, not its side
    vec3 view = normalize(-inRelPos);
    vec3 worldN = isTrunk ? inToCam : normalize(inRight * n.x + cross(view, inRight) * n.y + view * n.z);
    vec3 canopy = canopyColor(biome);
    if (biome == BIOME_AUTUMN) { // red, orange and yellow trees side by side, about canopyColor on average
        float hue = rand(h, 8u);
        canopy = hue < 0.4 ? vec3(0.23, 0.05, 0.02) : hue < 0.75 ? vec3(0.25, 0.10, 0.025) : vec3(0.23, 0.18, 0.035);
    }
    vec3 albedo = isTrunk ? vec3(0.06, 0.045, 0.03) : canopy * (0.8 + 0.4 * rand(h, 7u));
    if (!isTrunk) albedo *= 0.85 + 0.3 * leaf; // leaf clusters

    // sun: wrapped Lambert (foliage transmits), ray-traced terrain shadow, cloud shadow
    float wrap = clamp((dot(worldN, sunDir) + 0.35) / 1.35, 0.0, 1.0);
    float shadow = 0.0;
    if (sunDir.y > -0.02 && wrap > 0.0 && KEY_ON) {
        rayQueryEXT query;
        rayQueryInitializeEXT(query, tlas, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT, 0xFF,
                              inRelPos + scene.cameraFrac.xyz + vec3(0.0, 1.0, 0.0), 0.5, sunDir, 8000.0);
        while (rayQueryProceedEXT(query)) {
        }
        shadow = rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionNoneEXT ? 1.0 : 0.0;
        shadow *= cloudShadow(p, sunDir);
    }

    // sunlit twigs with the shade of the crown between them, some 3 m wide; the mean where they get too small to see
    vec2 twigs = uv * vec2(4.5 * sqrt(clump), 16.0) / 1.6;
    float spread = max(fwidth(twigs.x), fwidth(twigs.y));
    float lit = smoothstep(-0.12, 0.12, gradientNoise(vec3(twigs, float(h & 127u)), 142u));
    float sunlit = mix(0.15, 1.65, mix(lit, 0.5, smoothstep(0.7, 1.6, spread)));
    float selfShade = mix(0.45, 1.0, clamp(inUV.y * 1.2 + 1.5 * max(view.y, 0.0), 0.0, 1.0)); // inner / lower canopy is darker
    vec3 ambient = skyAmbient(SKY_LIGHT, p.y) * (0.55 + 0.45 * worldN.y) * selfShade;
    vec3 color = albedo * (KEY_COLOR * wrap * shadow * sunlit * mix(0.6, 1.0, selfShade) + ambient);
    outColor = vec4(sceneFog(color, inRelPos, scene), 1.0);
}
