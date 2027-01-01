#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.6 on 2026-12-26.
//
// Depth pass of the grass: cuts the leaflets out of the fern fronds and the petals out of the flowers. The shading pass (vegetation.frag) gets the shapes
// through its EQUAL depth test.

#include "flowers.glsl"
#include "ground_pieces.glsl"

// x: across the blade (-1 .. 1), y: along it (0 root, 1 tip); of a flower see flowers.glsl
layout (location = 5) in vec2 inUv;

// bit 5: fern, 9-11: FLOWER_*, 12-15: seed of the flower
layout (location = 6) flat in uint inKind;

const uint KIND_FERN = 32u;
const float LEAFLETS = 13.0; // per side

void main() {
    // bits 12-15 without a flower: the outline of a piece on the ground
    uint outline = (inKind >> 12) & 15u;
    if (((inKind >> 9) & 7u) == FLOWER_NONE && outline > 0u && outline < OUTLINE_SOLID) {
        vec2 uv = inUv;
        float lot = pieceLot(uv);
        if (!leafCovers(outline, uv, lot, max(length(dFdx(inUv)), length(dFdy(inUv))))) discard;
    }
    uint flower = (inKind >> 9) & 7u;
    if (flower != FLOWER_NONE) {
        float pixel = max(length(dFdx(inUv)), length(dFdy(inUv)));
        if (!flowerCovers(flower, inUv, float((inKind >> 12) & 15u), pixel)) discard;
    }
    if ((inKind & KIND_FERN) != 0u) {
        float across = abs(inUv.x);
        // leaflets point toward the tip, those of the two sides alternate
        float row = inUv.y * LEAFLETS - across * 1.3 + (inUv.x < 0.0 ? 0.5 : 0.0);
        float gap = abs(fract(row) - 0.5) * 2.0;
        // far away they are thinner than a pixel: the frond stays whole there
        float resolved = 1.0 - smoothstep(0.35, 0.8, fwidth(inUv.y) * LEAFLETS + 1.3 * fwidth(across));
        if (across > 0.07 && gap > mix(1.1, 0.88 - 0.55 * across * across, resolved)) discard;
    }
}
