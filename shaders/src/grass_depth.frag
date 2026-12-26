#version 460
//
// Created by Claude Opus 5.6 on 2026-12-26.
//
// Depth pass of the grass: cuts the leaflets out of the fern fronds. The shading pass (vegetation.frag) gets the shapes
// through its EQUAL depth test.

layout (location = 5) in vec2 inUv;           // x: across the blade (-1 .. 1), y: along it (0 root, 1 tip)
layout (location = 6) flat in uint inKind;    // bit 5: fern

const uint KIND_FERN = 32u;
const float LEAFLETS = 13.0; // per side

void main() {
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
