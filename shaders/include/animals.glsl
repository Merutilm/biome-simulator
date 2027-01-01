#ifndef ANIMALS_GLSL
#define ANIMALS_GLSL
//
// Created by Claude Opus 5.6 on 2026-12-28.
//
// The animals of the moment, src/render/AnimalBuffer.hpp. Define ANIMAL_BINDING before including.

struct AnimalInstance {
    ivec4 chunk;    // chunk of 64 m, w: kind
    vec4 place;     // m from its corner, w: scale
    vec4 velocity;  // m/s, w: cycles of the wings or the tail
    vec4 pose;      // yaw, pitch, roll, w: 0 .. 1 how much it moves

    // w: 2 * pattern + 0 .. 1 how far a sitting insect holds its wings up
    vec4 colour;
};

layout (std430, set = 0, binding = ANIMAL_BINDING) readonly buffer Animals {
    uvec4 animalHeader; // x: list in use
    AnimalInstance animals[];
};

#endif
