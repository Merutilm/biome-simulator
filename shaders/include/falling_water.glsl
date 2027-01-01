//
// Created by Claude Opus 5.6 on 2026-12-27.
//
// Waterfalls and surf around the camera, src/render/FallingWater.hpp. Define FALLING_BINDING before including.

#ifndef FALLING_WATER_GLSL
#define FALLING_WATER_GLSL

struct FallingPlace {
    vec4 lip;       // x, upper water level, z of the middle of the lip; w: half the width (m)
    vec4 direction; // xy: horizontal, into the rock; z: lower water level; w: 1 surf, 0 waterfall, -1 .. 0 waterfall, frozen by that share
                    // from 2 on snow from a bough (lip: relative to the camera): xy: drift (m/s), z: ground below it (m, negative), w: 2 + age (s)
};

const int MAX_FALLING_PLACES = 48;

// FallingWater::STRIDE: a header, the places with water, the snow from the boughs, the rings of drinking animals
const int FIRST_RING = 1 + MAX_FALLING_PLACES + 16;
const int FALLING_STRIDE = FIRST_RING + 8;

layout (std430, set = 0, binding = FALLING_BINDING) readonly buffer FallingPlaces { FallingPlace fallingPlaces[]; };

/**
 * Index of the header of a list, lip.x: number of falls, lip.y: of surf, lip.z: state of the sea (0 .. 1), lip.w: clock of its breakers,
 * direction.x: number of rings; the falls follow, then the surf.
 */
int fallingHeader(int list) { return list * FALLING_STRIDE; }

/** How much of a waterfall is ice, 0 .. 1. */
float frozenShare(FallingPlace fall) { return clamp(-fall.direction.w, 0.0, 1.0); }

/** m from the lip to the foot of the falling water, fall_reach in Density.hpp. */
float fallingReach(float drop) { return sqrt(max(drop, 0.0)); }

// the grid of the water surface, water.vert
const int GRID_QUADS = 192; // GPCWater::GRID_QUADS
const float INNER_CELL = 0.5;

// inland water grid (instance 1): swamps (swampLevel), rivers and lakes (their own level);
// the carved ground hides the surface wherever it rises above the level
const float SWAMP_RADIUS = 2400.0;

/** Size (m) of a cell of the grid of inland water, u: 0 in the middle .. 1 at the edge. */
float inlandCell(float u) { return INNER_CELL + 4.0 * SWAMP_RADIUS * u * u * u / float(GRID_QUADS / 2); }

/** The same at a point this far (m, along the longer axis) from the camera. */
float inlandCellAt(float away) {
    float linear = INNER_CELL * float(GRID_QUADS / 2), rest = SWAMP_RADIUS - linear;

    // Newton for the inverse of gridCoordinate (water.vert), from above: it cannot miss
    float u = min(away / linear, 1.0);
    [[dont_unroll]] for (int i = 0; i < 6; ++i) u -= (linear * u + rest * u * u * u * u - away) / (linear + 4.0 * rest * u * u * u);
    return inlandCell(clamp(u, 0.0, 1.0));
}

/** State of the sea, 0 .. 1 (WeatherCycle::getSea). */
float seaState(int list) { return fallingPlaces[fallingHeader(list)].lip.z; }

/** Number of the breaker that comes to the shore now, and how far it is: Breakers::getClock. */
float seaClock(int list) { return fallingPlaces[fallingHeader(list)].lip.w; }

#ifdef DENSITY_GLSL
/** How strongly the water of a fall stirs its pool at xz, 0 .. 1: the higher the fall, the farther. */
float poolStrength(vec2 xz, FallingPlace fall) {
    vec2 into = fall.direction.xy, from = xz - fall.lip.xz;
    float drop = fall.lip.y - fall.direction.z;
    float below = -dot(from, into) - fallingReach(drop);
    float beside = abs(dot(from, vec2(-into.y, into.x))) - fall.lip.w;
    if (below < -fallingReach(drop) - 1.0) return 0.0;
    return (1.0 - frozenShare(fall)) * exp(-max(below, 0.0) / (8.0 + 0.9 * drop)) * (1.0 - smoothstep(0.0, 14.0, beside));
}

/** Water of a pool: its height over the level (m) and how broken its surface is (about -1 .. 1, for the foam). */
struct PoolWave {
    float height;
    float churn;
};

// poolStrength where the waves have died away. Whoever asks for them stops there: with a step in their height the slope from the
// neighbouring pixels would draw a line of dots over the river
const float POOL_CALM = 0.02;

/** It boils under the fall and runs off in steep waves. strength: poolStrength */
PoolWave poolWave(vec2 xz, FallingPlace fall, float strength, float t) {
    strength = max(strength - POOL_CALM, 0.0) / (1.0 - POOL_CALM);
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
