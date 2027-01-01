#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
#extension GL_EXT_ray_query : require
//
// Created by Claude Opus 5.5 on 2026-12-24.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// Far tree impostor: a procedural silhouette by the form of the species (round crown, cone with tiers, flat cap, column, pads
// of an old pine; several crowns for a clump) with leafy noise edges, a pseudo-volumetric normal (sphere / cone around the
// trunk axis, facing the camera), wrapped sun light with a ray-traced terrain shadow (mountain shadows in the
// evening), cloud shadow, sky ambient darkening towards the bottom, aerial perspective like everything else.

#include "scene_common.glsl"
#include "density.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (set = 0, binding = 0) uniform accelerationStructureEXT tlas;

#define SURFACE_BINDING 1
#include "clouds.glsl"
#include "climate.glsl"
#include "vegetation_common.glsl"

layout (location = 0) in vec3 inRelPos;
layout (location = 1) in vec2 inUV;
layout (location = 2) flat in uvec3 inInfo;
layout (location = 3) flat in vec3 inRight;
layout (location = 4) flat in vec3 inToCam;
layout (location = 5) flat in vec4 inCrown;
layout (location = 6) flat in float inSnow;
layout (location = 0) out vec4 outColor;

// FarTrees::Form
const uint FORM_CONE = 2u;
const uint FORM_CAP = 3u;
const uint FORM_COLUMN = 4u;
const uint FORM_TIERS = 5u;

float rand(uint h, uint k) { return float((h >> k) & 255u) / 255.0; }

// signed coverage (> 0 inside) and the local normal (x across, y up, z towards the camera)
// above: 0 seen from the side .. 1 from above, where a cone is round
float crown(vec2 uv, uint form, vec2 centre, vec2 size, float above, out vec3 n) {
    vec2 q = (uv - centre) / size;
    if (form == FORM_CONE) { // conifer: cone with drooping tiers, apex at the top
        float v = clamp((uv.y - centre.y + size.y) / (2.0 * size.y), 0.0, 1.0); // 0 bottom .. 1 apex
        float tier = fract(v * 7.0);
        float r = (1.0 - v) * (0.85 + 0.25 * tier);
        float cover = r - abs(q.x);
        n = normalize(vec3(q.x / max(r, 0.05), 0.45 + 0.3 * tier, sqrt(max(1.0 - (q.x * q.x) / max(r * r, 1e-3), 0.0))));
        cover = min(cover, min(v, 1.0 - v + 0.02) * 4.0);
        return mix(cover, 1.0 - length(q), above);
    }
    if (form == FORM_COLUMN) { // CrownShape::COLUMN in TreeGenerator.cpp
        float v = clamp(0.5 * q.y + 0.5, 0.0, 1.0);
        float r = pow(max(sin(3.14159 * pow(v, 0.65)), 0.0), 0.8);
        n = normalize(vec3(q.x / max(r, 0.05), 0.5 * q.y + 0.25, sqrt(max(1.0 - (q.x * q.x) / max(r * r, 1e-3), 0.0))));
        return min(r - abs(q.x), 4.0 * min(v, 1.0 - v));
    }
    float r2 = dot(q, q);
    n = normalize(vec3(q.x, q.y + 0.25, sqrt(max(1.0 - r2, 0.0))));
    return 1.0 - sqrt(r2);
}

void main() {
    uint form = inInfo.x, h = inInfo.y;
    float clump = float(inInfo.z);
    vec2 uv = vec2(inUV.x, inUV.y);

    // places on the twigs and how far they lie apart in the picture. Here and not where they are needed: the pixels beside the card,
    // which only this keeps alive, trace no ray then
    vec2 twigs = uv * vec2(4.5 * sqrt(clump), 16.0) / 1.6;
    float spread = max(fwidth(twigs.x), fwidth(twigs.y));

    // leafy breakup: the silhouette edge is noise-eroded (scale relative to the impostor)
    float leaf = gradientNoise(vec3(uv * vec2(7.0, 9.0), float(h & 63u)), 140u) * 0.5 +
                 gradientNoise(vec3(uv * vec2(17.0, 21.0), float(h & 63u) + 3.0), 141u) * 0.25;

    vec3 n = vec3(0.0, 0.0, 1.0);
    float above = smoothstep(0.45, 0.9, normalize(-inRelPos).y);
    float cover = -1.0;
    float trunk = -1.0;
    bool several = clump > 1.5;
    int crowns = clump > 12.0 ? 9 : clump > 2.5 ? 5 : several ? 2 : form == FORM_TIERS ? 6 : 1;

    // the crowns of a clump stand before one another down to the lower ones
    float base = clump > 2.5 ? 0.6 * inCrown.w : inCrown.w;
    [[dont_unroll]] for (int i = 0; i < crowns; ++i) {
        uint hi = h * (uint(i) * 2654435761u + 1u);
        vec2 centre = vec2(0.0, 0.5 + 0.5 * base), size = vec2(1.0, 0.5 - 0.5 * base);
        if (several) {
            float wide = (crowns > 5 ? 0.38 : crowns > 2 ? 0.5 : 0.66) * (0.8 + 0.4 * rand(hi, 19u));
            float top = 1.0 - 0.3 * rand(hi, 11u);
            float deep = 0.5 * (inCrown.w < base + 0.01 ? top - base * top : 1.0 - inCrown.w);
            centre = vec2((2.0 * rand(hi, 3u) - 1.0) * (1.0 - wide), top - deep - (base < inCrown.w ? rand(hi, 5u) * (inCrown.w - base) : 0.0));
            size = vec2(wide, deep);
        } else if (form == FORM_TIERS) {
            // crownPads in TreeGenerator.cpp: to both sides in turns, the last one on the top
            float u = float(i) / float(crowns - 1);
            float side = i + 1 == crowns ? 0.0 : (i & 1) == 0 ? 1.0 : -1.0;
            size = vec2(0.55 + 0.1 * rand(hi, 19u), 0.11 * (1.0 - base) + 0.02);
            centre = vec2(side * (1.0 - size.x) * (1.0 - 0.45 * u) * (0.4 + 0.6 * rand(hi, 3u)), mix(base + size.y, 1.0 - size.y, u));
        }
        vec3 nc;
        float c = crown(uv, form, centre, size, above, nc);

        // pads grow on one trunk, the other crowns have one each
        float foot = form == FORM_TIERS && !several ? 0.0 : centre.x;
        float reach = form == FORM_TIERS && !several ? 0.92 : centre.y;
        if (uv.y < reach) trunk = max(trunk, (form == FORM_CAP ? 0.045 : 0.06) * (several ? size.x : 1.0) - abs(uv.x - foot));
        if (c > cover) {
            cover = c;
            n = nc;
        }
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
    vec3 albedo = isTrunk ? vec3(0.06, 0.045, 0.03) : mix(inCrown.rgb, SNOW_ALBEDO, SNOW_CROWN_SHARE * inSnow) * (0.75 + 0.35 * rand(h, 7u));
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
        shadow *= distantShadow(p, sunDir);
    }

    // sunlit twigs with the shade of the crown between them, some 3 m wide; the mean where they get too small to see
    float lit = smoothstep(-0.12, 0.12, gradientNoise(vec3(twigs, float(h & 127u)), 142u));
    float sunlit = mix(0.15, 1.65, mix(lit, 0.5, smoothstep(0.7, 1.6, spread)));
    float selfShade = mix(0.45, 1.0, clamp(inUV.y * 1.2 + 1.5 * max(view.y, 0.0), 0.0, 1.0)); // inner / lower canopy is darker
    vec3 ambient = skyAmbient(SKY_LIGHT, p.y) * (0.55 + 0.45 * worldN.y) * selfShade;

    // snow in a crown is lit mostly by other snow, and nothing here tells of the shade of the trees around, which is seen on snow
    ambient = mix(ambient, vec3(dot(ambient, vec3(0.2126, 0.7152, 0.0722))), 0.4 * inSnow);
    float open = mix(1.0, 0.6, inSnow);
    vec3 color = albedo * (KEY_COLOR * wrap * shadow * sunlit * open * mix(0.6, 1.0, selfShade) + ambient);
    outColor = vec4(sceneFog(color, inRelPos, scene), 1.0);
}
