//
// Created by Claude Opus 5.6 on 2026-12-27.
//
// Puddles and the rings of the rain drops (ENVIRONMENT_EFFECTS_DESIGN.md). Requires density.glsl (gradientNoise, hashLattice).

#ifndef RAIN_GLSL
#define RAIN_GLSL

/**
 * Share of standing water at p, 0 .. 1: the hollows of the ground fill up while it is wet and dry from their edges.
 * upY: y of the geometric normal (1 = flat), wetness: rainAt().x
 */
float puddle(vec3 p, float upY, float wetness) {
    float level = smoothstep(0.955, 0.992, upY) * wetness;
    if (level <= 0.0) return 0.0;
    float hollow = gradientNoise(vec3(p.xz / 5.5, 2.7), 170u) + 0.6 * gradientNoise(vec3(p.xz / 1.7, 5.2), 171u) +
                   0.12 * gradientNoise(vec3(p.xz / 0.5, 8.4), 172u);

    // the last of the water stands only in the deepest places, otherwise it would end in a line where the level is 0
    return smoothstep(0.0, 0.10, hollow + 0.42 * level - 0.58 - 0.8 * max(1.0 - 5.0 * level, 0.0));
}

/** Slope of a water surface under falling drops: every cell of 0.4 m sends out a ring at its own time. rain: share of the cells hit. */
vec2 rainRipples(vec2 xz, float t, float rain) {
    const float CELL = 0.4;
    const int LAYERS = 2;
    vec2 slope = vec2(0.0);
    for (int i = 0; i < LAYERS; ++i) {
        vec2 q = xz / CELL + float(i) * vec2(0.5, 0.37);
        ivec2 cell = ivec2(floor(q));
        uint first = hashLattice(ivec3(cell, i), 173u);
        float clock = t * 1.6 + float(first & 1023u) / 1023.0;
        float age = fract(clock);

        // another place in the cell for every drop
        uint h = hashLattice(ivec3(cell, int(floor(clock)) & 4095), 174u + uint(i));
        if (float(h & 255u) / 255.0 > rain) h = 0u;
        vec2 centre = 0.3 + 0.4 * vec2((h >> 8) & 255u, (h >> 16) & 255u) / 255.0;
        vec2 d = q - vec2(cell) - centre;
        float r = length(d);
        float front = (r - age * 0.3) / 0.045;
        float wave = h == 0u ? 0.0 : sin(front * 3.0) * exp(-front * front) * (1.0 - age) * (1.0 - age);
        slope += d / max(r, 1e-3) * wave;
    }
    return slope * 0.14;
}

#endif
