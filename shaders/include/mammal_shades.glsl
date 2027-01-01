#ifndef MAMMAL_SHADES_GLSL
#define MAMMAL_SHADES_GLSL
//
// Created by Claude Opus 5.6 on 2026-12-29.
//
// Shadows of the mammals near the camera, src/render/MammalBuffer.hpp. Define SHADE_BINDING before including.

// MammalRig::CAPSULES, MammalBuffer::SHADED
const uint SHADE_PIECES = 17u;
const uint SHADES = 12u;

struct MammalShade {
    ivec4 chunk;    // chunk of 64 m
    vec4 ball;      // around the animal, m from the corner of the chunk; w: radius
    vec4 pieces[2 * SHADE_PIECES]; // ends of the parts of the body, m from the middle of the ball; w: radius
};

layout (std430, set = 0, binding = SHADE_BINDING) readonly buffer MammalShades {
    uvec4 shadeHeader; // x: list in use, y: animals in it, z: sunDir.xz (snorm) and w: its y and the age of the moon (snorm), for shaders without a scene
    MammalShade shades[];
};

/** m, between the ray from p along the unit vector dir and the line from a to b. */
float rayToLine(vec3 p, vec3 dir, vec3 a, vec3 b) {
    vec3 u = b - a, w = a - p;
    float uu = dot(u, u), ud = dot(u, dir);
    float s = clamp((ud * dot(w, dir) - dot(w, u)) / max(uu - ud * ud, 1e-5), 0.0, 1.0);
    vec3 on = a + s * u - p;
    return length(on - dir * max(dot(on, dir), 0.0));
}

/** Whether the shadow of an animal may fall on something at most wide m around a place, or the animal stands beside it. */
bool mammalBeside(ivec3 chunk, vec3 local, vec3 sun, float wide) {
    bool found = false;
    [[dont_unroll]] for (uint i = 0u; i < shadeHeader.y && !found; ++i) {
        uint at = shadeHeader.x * SHADES + i;
        vec4 ball = shades[at].ball;
        vec3 p = local - vec3(shades[at].chunk.xyz - chunk) * 64.0 - ball.xyz;
        float ahead = max(-dot(p, sun), 0.0);
        found = (ahead < 9.0 * ball.w + wide && length(p + sun * ahead) < ball.w + wide) || length(p) < 1.6 * ball.w + wide;
    }
    return found;
}

/** Light of the sun that the animals leave to a point of the ground. local: m from the chunk; near: the open sky they leave to it */
float mammalShadow(ivec3 chunk, vec3 local, vec3 sun, out float near) {
    float light = 1.0;
    near = 1.0;
    [[dont_unroll]] for (uint i = 0u; i < shadeHeader.y; ++i) {
        uint at = shadeHeader.x * SHADES + i;
        vec4 ball = shades[at].ball;
        vec3 p = local - vec3(shades[at].chunk.xyz - chunk) * 64.0 - ball.xyz;

        // the ray comes near the animal, or the point lies beside it
        float ahead = max(-dot(p, sun), 0.0);
        bool shaded = ahead < 9.0 * ball.w && length(p + sun * ahead) < ball.w, beside = dot(p, p) < 2.5 * ball.w * ball.w;
        if (shaded || beside) {
            float soft = 0.012 + 0.012 * ahead, clear = 1e9;
            [[dont_unroll]] for (uint k = 0u; k < SHADE_PIECES; ++k) {
                vec4 a = shades[at].pieces[2u * k], b = shades[at].pieces[2u * k + 1u];
                if (shaded) clear = min(clear, rayToLine(p, sun, a.xyz, b.xyz) - a.w);

                // the trunk hides the sky, each foot the light around it
                bool trunk = k < 2u, foot = k >= 5u && (k - 5u) % 3u == 2u;
                if (beside && (trunk || foot)) {
                    vec3 way = trunk ? 0.5 * (a.xyz + b.xyz) - p : b.xyz - p;
                    float share = a.w * a.w / max(dot(way, way), a.w * a.w);
                    near *= 1.0 - (trunk ? 0.35 : 0.30) * share;
                }
            }
            if (shaded) light *= smoothstep(-soft, soft, clear);
        }
    }
    return light;
}

#endif
