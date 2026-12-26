//
// Created by Claude Opus 5.6 on 2026-12-27.
//
// Waterfalls and surf around the camera, src/render/FallingWater.hpp. Define FALLING_BINDING before including.

#ifndef FALLING_WATER_GLSL
#define FALLING_WATER_GLSL

struct FallingPlace {
    vec4 lip;       // x, upper water level, z of the middle of the lip; w: half the width (m)
    vec4 direction; // xy: horizontal, into the rock; z: lower water level; w: 0 waterfall, 1 surf
};

const int MAX_FALLING_PLACES = 24;

layout (std430, set = 0, binding = FALLING_BINDING) readonly buffer FallingPlaces { FallingPlace fallingPlaces[]; };

/** Index of the header of a list, lip.x: number of falls, lip.y: of surf; the falls follow, then the surf. */
int fallingHeader(int list) { return list * (MAX_FALLING_PLACES + 1); }

/** m from the lip to the foot of the falling water, fall_reach in Density.hpp. */
float fallingReach(float drop) { return sqrt(max(drop, 0.0)); }

#endif
