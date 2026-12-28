#ifndef FOOTPRINTS_GLSL
#define FOOTPRINTS_GLSL
//
// Created by Claude Opus 5.6 on 2026-12-28.
//
// Prints of feet and hooves in soft ground, src/render/Footprints.hpp. Define FOOTPRINT_BINDING before including.

struct Print {
    ivec2 cell;
    uint form;
    float time;
};

layout (std430, set = 0, binding = FOOTPRINT_BINDING) readonly buffer Footprints {
    uvec4 printHeader;
    Print prints[];
};

// Footprints
const int PRINT_CELLS = 64;
const int PRINT_SLOTS = 4;

struct Pressed {
    // 0 .. 1, how far the ground is pressed down, below 0 on the rim
    float depth;

    // of the height along x and z, for a print 1 m deep
    vec2 slope;

    // share of the light of the sun that gets in
    float light;
};

/** Distance (m) from the edge of a sole or a hoof, below 0 inside. q: x to the right, y toward the toes */
float soleEdge(vec2 q, uint kind) {
    if (kind == 2u) {
        // two halves, pointed in front
        q.x = abs(q.x) - 0.017 + 0.10 * max(q.y, 0.0);
        return (length(q / vec2(0.013, 0.036)) - 1.0) * 0.013;
    }
    q.x *= kind == 0u ? 1.0 : -1.0;
    q.x -= 0.012 * smoothstep(-0.05, 0.12, q.y);
    float sole = (length((q - vec2(0.0, 0.055)) / vec2(0.051, 0.092)) - 1.0) * 0.051;
    float heel = (length((q + vec2(0.0, 0.098)) / vec2(0.036, 0.050)) - 1.0) * 0.036;

    // joined at the arch
    float h = clamp(0.5 + 0.5 * (heel - sole) / 0.03, 0.0, 1.0);
    return mix(heel, sole, h) - 0.03 * h * (1.0 - h);
}

/** Depth of one print at q. soft: width of its walls (m) */
float pressedAt(vec2 q, uint kind, float soft) {
    float edge = soleEdge(q, kind);
    float inside = smoothstep(0.35 * soft, -soft, edge);
    float beside = (edge - 0.75 * soft) / (0.8 * soft);
    float rim = exp(-beside * beside);

    // the profile of the boot
    float tread = kind == 2u ? 0.0 : 0.09 * smoothstep(0.3, 0.7, abs(fract(q.y * 42.0) - 0.5) * 2.0);
    return inside * (1.0 - tread) - 0.22 * rim;
}

/**
 * The prints at a point of the ground. world: chunk coordinates * 64, at: m from there; soft: width of the walls (m);
 * life: s until they have worn away; sun: toward the light; deep: depth of a full print (m)
 */
Pressed footprintAt(ivec2 world, vec2 at, float soft, float life, float deep, vec3 sun, float t) {
    Pressed result = Pressed(0.0, vec2(0.0), 1.0);
    ivec2 corner = ivec2(floor(at - 0.5));
    [[dont_unroll]] for (int i = 0; i < 4 * PRINT_SLOTS; ++i) {
        ivec2 near = corner + ivec2((i / PRINT_SLOTS) & 1, i / (2 * PRINT_SLOTS));
        ivec2 wrapped = (world + near) & (PRINT_CELLS - 1);
        Print one = prints[(wrapped.y * PRINT_CELLS + wrapped.x) * PRINT_SLOTS + i % PRINT_SLOTS];
        float age = t - one.time;
        if (one.form >> 26 != 0u && one.cell == world + near && age < life) {
            vec2 centre = vec2(near) + (vec2(one.form & 255u, (one.form >> 8) & 255u) + 0.5) / 256.0;
            vec2 d = at - centre;
            float yaw = float((one.form >> 16) & 255u) * (6.2831853 / 256.0), s = sin(yaw), c = cos(yaw);
            uint kind = (one.form >> 24) & 3u;
            float strength = float(one.form >> 26) / 63.0 * (1.0 - smoothstep(0.4 * life, life, age));
            if (dot(d, d) < 0.05) {
                // toes (s, c), right hand (-c, s) as in moveCamera
                mat2 turned = mat2(-c, s, s, c);
                const float E = 0.004;
                float h = pressedAt(turned * d, kind, soft);
                float hx = pressedAt(turned * (d + vec2(E, 0.0)), kind, soft), hz = pressedAt(turned * (d + vec2(0.0, E)), kind, soft);
                if (strength * abs(h) > abs(result.depth)) {
                    result.depth = strength * h;
                    result.slope = -strength * vec2(hx - h, hz - h) / E;

                    // the walls stand in the light: the ground a little toward the sun rises above its ray
                    float reach = 0.6 * deep * strength / max(sun.y, 0.15);
                    float before = pressedAt(turned * (d + normalize(sun.xz + 1e-5) * min(reach, 0.09)), kind, soft);
                    result.light = 1.0 - 0.85 * smoothstep(0.15, 0.6, strength * (h - before));
                }
            }
        }
    }
    return result;
}

#endif
