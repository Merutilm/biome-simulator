#ifndef ANIMALS_GLSL
#define ANIMALS_GLSL
//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
//
// The animals of the moment, src/render/AnimalBuffer.hpp. Define ANIMAL_BINDING before including.

struct AnimalInstance {
    ivec4 chunk;    // chunk of 64 m, w: kind, + 16 with antlers
    vec4 place;     // m from its corner, w: scale
    vec4 velocity;  // m/s, w: cycles of the gait, the wings or the tail
    vec4 pose;      // yaw, pitch, roll, w: 0 .. 1 how much it moves
    vec4 colour;    // w: 0 .. 1 head at the ground
};

layout (std430, set = 0, binding = ANIMAL_BINDING) readonly buffer Animals {
    uvec4 animalHeader; // x: list in use, y: number of deer at its start that shade the ground
    AnimalInstance animals[];
};

// AnimalBuffer::CAPACITY
const uint ANIMAL_CAPACITY = 790u;

/** m, between the ray from p along the unit vector dir and the line from a to b. */
float rayToLine(vec3 p, vec3 dir, vec3 a, vec3 b) {
    vec3 u = b - a, w = a - p;
    float uu = dot(u, u), ud = dot(u, dir);
    float s = clamp((ud * dot(w, dir) - dot(w, u)) / max(uu - ud * ud, 1e-5), 0.0, 1.0);
    vec3 on = a + s * u - p;
    return length(on - dir * max(dot(on, dir), 0.0));
}

/** Light of the sun that the deer leave to a point of the ground. local: m from the chunk; near: the open sky they leave to it */
float animalShadow(ivec3 chunk, vec3 local, vec3 sun, out float near) {
    float light = 1.0;
    near = 1.0;
    [[dont_unroll]] for (uint i = 0u; i < animalHeader.y; ++i) {
        AnimalInstance deer = animals[animalHeader.x * ANIMAL_CAPACITY + i];
        vec3 at = vec3(deer.chunk.xyz - chunk) * 64.0 + deer.place.xyz - local;
        float size = deer.place.w;
        vec3 middle = at + vec3(0.0, 0.8 * size, 0.0);

        // no farther from the ray than its head reaches
        float ahead = max(dot(middle, sun), 0.0);
        if (ahead < 12.0 && length(middle - sun * ahead) < 1.4 * size) {
            vec3 forward = vec3(sin(deer.pose.x), sin(deer.pose.y), cos(deer.pose.x));
            float soft = 0.02 + 0.012 * ahead;
            float body = rayToLine(vec3(0.0), sun, middle - 0.40 * size * forward, middle + 0.28 * size * forward) - 0.19 * size;
            vec3 chest = middle + size * (0.40 * forward + vec3(0.0, 0.10, 0.0));
            vec3 head = chest + size * mix(vec3(0.0, 0.44, 0.0) + 0.42 * forward, vec3(0.0, -0.62, 0.0) + 0.55 * forward, deer.colour.w);
            float neck = rayToLine(vec3(0.0), sun, chest, head) - 0.065 * size;
            float legs = min(rayToLine(vec3(0.0), sun, at + 0.31 * size * forward, middle + 0.31 * size * forward),
                             rayToLine(vec3(0.0), sun, at - 0.44 * size * forward, middle - 0.40 * size * forward)) - 0.05 * size;
            light *= smoothstep(-soft, soft, min(min(body, neck), legs));
        }
        near *= 1.0 - 0.45 * exp(-dot(at.xz, at.xz) / (0.30 * size * size));
    }
    return light;
}

#endif
