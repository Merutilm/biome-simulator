//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#ifndef LEAF_KIND_GLSL
#define LEAF_KIND_GLSL

// bits of the kind of a vertex (vegetation.vert): shape of its leaves, moss on the bark, and uv lies in the atlas
const uint LEAF_SHAPE_SHIFT = 15u;
const uint MOSS_SHIFT = 18u;
const uint LEAF_SINGLE = 1u << 22;

// a card with a twig in flower instead of leaves
const uint LEAF_BLOSSOM = 32u;

/** uv of a card of blossoms, one of the four in its layer (bakeBlossoms in MaterialBake.cpp). lot: any number of the card. */
vec2 blossomUv(vec2 uv, uint lot) {
    uint cell = (lot * 2654435769u) >> 30;
    return 0.5 * (uv + vec2(cell & 1u, cell >> 1));
}

#endif
