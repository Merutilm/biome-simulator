//
// Created by Claude Opus 5.6 on 2027-01-01.
//
// The one place of the scene that stands for a texel of the quarter resolution passes (light shafts, clouds).

#ifndef QUARTER_DEPTH_GLSL
#define QUARTER_DEPTH_GLSL

/**
 * Depth of the scene for the texel of a quarter resolution pass with its centre at uv. That centre lies between two pixels of the
 * scene: a little to one side of it, or the rounding would choose another one in every pass.
 */
float quarterDepth(sampler2D depth, vec2 uv) { return textureLod(depth, uv + 0.25 / vec2(textureSize(depth, 0)), 0.0).r; }

#endif
