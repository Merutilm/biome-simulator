//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Points of light on what is made of many small facets: snow, drops and rime on blades. Needs density.glsl
// (hashLattice). A function of the place, the view and the light alone: whoever stands still sees them stand still.

#ifndef GLINTS_GLSL
#define GLINTS_GLSL

struct Sparkle {
    // of the cells of the lattice that hold a facet
    float share;

    // that a facet shines, for one in any direction
    float chance;

    // times the light on the surface
    float peak;
};

// snow crystals. Sand and wet rock have none: on sand they were hardly seen
const Sparkle SPARKLE_SNOW = Sparkle(0.55, 0.0030, 5.0);

/**
 * Light of the glints at a point, times that on the surface. at: m in the chunk, halfway: between the light and the eye, pixel: m
 * that a pixel covers there. The cells grow with the pixel, so that no point is smaller than one, and more of them shine more
 * faintly: the mean stays.
 */
float glints(vec3 at, ivec3 chunk, vec3 n, vec3 halfway, float pixel, Sparkle s) {
    const int CELLS = 128;
    const float FARTHEST = 3.5;
    float level = max(log2(1.5 * pixel * float(CELLS)), 0.0);
    if (level >= FARTHEST) return 0.0;
    float sum = 0.0;
    int finer = int(level);
    [[dont_unroll]] for (int i = 0; i < 2; ++i) {
        int l = finer + i;
        float size = float(1 << l) / float(CELLS);
        vec3 q = at / size, cell = floor(q);

        // 64 m of a chunk hold a whole number of cells
        uint h = hashLattice(ivec3(cell) + chunk * ((64 * CELLS) >> l), 151u + uint(l));
        if (float(h >> 24) < s.share * 256.0) {
            float more = float(1 << (2 * l));
            vec3 facet = normalize(vec3(h & 255u, (h >> 8) & 255u, (h >> 16) & 255u) / 127.5 - 1.0 + 1e-3);
            float turned = 1.0 - min(s.chance * more, 0.5);
            float lit = smoothstep(turned, 0.5 + 0.5 * turned, abs(dot(facet, halfway)));

            // the point lies in the middle of its cell, seen along the normal
            uint k = (h ^ (h >> 15)) * 0x846ca68bu;
            vec3 away = (q - cell - 0.25 - vec3((k >> 8) & 255u, (k >> 16) & 255u, k >> 24) / 510.0) * size;
            away -= n * dot(away, n);
            float width = max(0.0012, 0.75 * pixel);
            sum += (i == 0 ? 1.0 - fract(level) : fract(level)) * lit * exp(-dot(away, away) / (width * width)) * min(24.0 / more, s.peak);
        }
    }
    return sum * (1.0 - smoothstep(FARTHEST - 1.0, FARTHEST, level));
}

#endif
