//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-30.
//
// The land beyond the chunks (GPCFarTerrain): a grid over the heights of the surface cache, whose cells grow with the
// distance like the texels of its levels. Includers include surface_cache.glsl with SURFACE_BINDING before.

#ifndef FAR_TERRAIN_GLSL
#define FAR_TERRAIN_GLSL

// GPCFarTerrain::BLOCK: cells along a side of a block
const int FAR_BLOCK = 32;

// GPCFarTerrain::LEVEL_REACH: texels, half the side of the square up to which a level is drawn
const float FAR_LEVEL_REACH = 176.0;

/** Share of the next coarser level at xz, 1 where a level ends: its grid and its heights have turned into the coarser ones there. */
float farMorph(vec2 xz, int level) {
    if (level >= SURFACE_LEVELS - 1) return 0.0;
    vec2 d = abs(xz - cameraWorld(scene).xz);
    return clamp((max(d.x, d.y) / (FAR_LEVEL_REACH * float(1 << level)) - 0.75) / 0.2, 0.0, 1.0);
}

/** Water level where a river or a lake covers xz, far below the ground elsewhere. ground: height there. */
float farWater(vec2 xz, float ground, int level) {
    vec3 at = vec3(surfaceUV(xz, level), float(level));
    float inland = textureLod(surfaceClimate, at, 0.0).w > 0.5 ? textureLod(surfaceHeights, vec3(at.xy, float(2 * level + 1)), 0.0).r : -1e9;
    return ground < SEA_LEVEL ? max(inland, SEA_LEVEL) : inland;
}

/** x: share of the ground at xz under rivers, y: 1 in a lake. */
vec2 riversAndLakes(vec2 xz, int level) {
    return textureLod(surfaceClimate, vec3(surfaceUV(xz, level), float(2 * SURFACE_LEVELS + level)), 0.0).zw;
}

#endif
