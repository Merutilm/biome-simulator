#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.6 on 2026-12-26.
//
// Depth pass of the vegetation: cuts the leaf shapes out of the cards. The only place with this test, the shading pass
// (vegetation.frag) gets the shapes through its EQUAL depth test.

#define MAT_BINDING 5

#include "scene_common.glsl"
#include "materials.glsl"
#include "flowers.glsl"
#include "density.glsl"
#include "vegetation_common.glsl"

layout (location = 0) in vec3 inRelPos;
layout (location = 2) in vec3 inAlbedo; // SNOW_CUSHION: the place on the host (m)
layout (location = 3) flat in uint inMaterial;
layout (location = 5) in vec2 inUv;
layout (location = 6) flat in uint inKind; // bits 0-1: leaf card variant (3 none), 5: LEAF_BLOSSOM

const uint MATERIAL_LEAF = 1u;

void main() {
    uint card = inKind & 3u;
    if (inMaterial == MATERIAL_LEAF && card < 3u && (inKind & LEAF_BLOSSOM) != 0u) {
        if (blossomAt(inUv, max(length(dFdx(inUv)), length(dFdy(inUv)))).w == 0.0) discard;
    } else if (inMaterial == MATERIAL_LEAF && card < 3u) {
        // coverage kept through the mips: threshold scaled by the lod
        float alpha = texture(matAlbedo, vec3(inUv, float(MAT_LEAF_BROAD + int(card)))).a;
        float lod = textureQueryLod(matAlbedo, inUv).x;
        if (alpha * (1.0 + 0.3 * max(lod, 0.0)) < 0.5) discard;
    } else if (inMaterial == MATERIAL_LEAF && inKind == SNOW_CUSHION) {
        // a ragged rim, as far as one can see it
        float away = length(inRelPos);
        if (away < 14.0) {
            float torn = 0.6 + 1.6 * gradientNoise(inAlbedo * 17.0, 229u) + 0.8 * gradientNoise(inAlbedo * 61.0, 230u);
            if (inUv.x < 0.024 * torn * (1.0 - smoothstep(8.0, 14.0, away))) discard;
        }
    }
}
