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

const int MAX_FALLING_PLACES = 48;

layout (std430, set = 0, binding = FALLING_BINDING) readonly buffer FallingPlaces { FallingPlace fallingPlaces[]; };

/** Index of the header of a list, lip.x: number of falls, lip.y: of surf, lip.z: state of the sea (0 .. 1); the falls follow, then the surf. */
int fallingHeader(int list) { return list * (MAX_FALLING_PLACES + 1); }

/** m from the lip to the foot of the falling water, fall_reach in Density.hpp. */
float fallingReach(float drop) { return sqrt(max(drop, 0.0)); }

/** State of the sea, 0 .. 1 (WeatherCycle::getSea). */
float seaState(int list) { return fallingPlaces[fallingHeader(list)].lip.z; }

#ifdef DENSITY_GLSL
/** How strongly the water of a fall stirs its pool at xz, 0 .. 1: the higher the fall, the farther. */
float poolStrength(vec2 xz, FallingPlace fall) {
    vec2 into = fall.direction.xy, from = xz - fall.lip.xz;
    float drop = fall.lip.y - fall.direction.z;
    float below = -dot(from, into) - fallingReach(drop);
    float beside = abs(dot(from, vec2(-into.y, into.x))) - fall.lip.w;
    if (below < -fallingReach(drop) - 1.0) return 0.0;
    return exp(-max(below, 0.0) / (8.0 + 0.9 * drop)) * (1.0 - smoothstep(0.0, 14.0, beside));
}

/** Water of a pool: its height over the level (m) and how broken its surface is (about -1 .. 1, for the foam). */
struct PoolWave {
    float height;
    float churn;
};

/** It boils under the fall and runs off in steep waves. strength: poolStrength */
PoolWave poolWave(vec2 xz, FallingPlace fall, float strength, float t) {
    vec2 into = fall.direction.xy;
    float drop = fall.lip.y - fall.direction.z;
    float below = -dot(xz - fall.lip.xz, into) - fallingReach(drop);
    vec2 moving = xz + into * t * 0.6 * sqrt(drop);
    float chop = gradientNoise(vec3(moving * 0.42, t * 0.7), 104u);
    float fine = gradientNoise(vec3(moving * 1.3, t * 1.2), 105u);
    float run = sin(1.0 * below - 3.1 * t + 3.5 * chop);
    float boil = exp(-below * below / 20.0) * (0.6 + chop);
    return PoolWave(0.17 * sqrt(drop) * strength * (0.5 * run + 1.4 * chop + 0.55 * fine + 1.1 * boil), chop + 0.7 * fine);
}
#endif

#endif
