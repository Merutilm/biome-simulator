//
// Created by Claude Opus 5.6 on 2027-01-01.
//
// How high a wave has to climb to get to a place on the beach. Needs `scene`, density.glsl and surface_cache.glsl with SURFACE_BINDING.

#ifndef SHORE_CLIMB_GLSL
#define SHORE_CLIMB_GLSL

// rays around a place where the sand remembers what they find (near_water.comp), and where each vertex sends them (water.vert)
const int CLIMB_RAYS = 24;
const int COARSE_CLIMB_RAYS = 6;

/**
 * m above the sea: over the lowest ridge before the place, and the way takes some of the force, so that no water stands in the hollows
 * behind a dune. 99: no sea near it. ground: m above the sea, as it is drawn. shore_climb in Breakers.hpp
 * All samples of all rays count, the lower the more: the least of them alone jumps where another ray or another sample becomes the
 * least, and the edge of the water had corners like torn paper there.
 */
float shoreClimb(vec2 xz, float ground, int rays) {
    if (ground <= 0.0) return 0.0;

    // m, a little lower than the best way where several are about as good
    const float SOFT = 0.1;
    float sum = 0.0, least = 99.0;
    int level = surfaceLevel(xz);

    // 9 samples per ray, 5 on the coarse ones: 1, 2.25 .. 30 m, 3, 7 .. 33 m
    vec3 steps = rays >= CLIMB_RAYS ? vec3(1.0, 1.25, 1.0) : vec3(3.0, 1.45, 2.6);
    [[dont_unroll]] for (int k = 0; k < rays; ++k) {
        float angle = 6.2831853 * float(k) / float(rays), top = ground, before = ground, away = 0.0;

        // what lies farther away costs more than this: it would add nothing
        [[dont_unroll]] for (float r = steps.x; r < 35.0 && top + 0.05 * away < min(least + 0.7, 6.0); r = steps.y * r + steps.z) {
            vec2 at = xz + r * vec2(cos(angle), sin(angle));
            SurfaceSample s = surfaceAt(at, level);
            float there = s.height - SEA_LEVEL;
            if (abs(there) < 9.0) there += groundNoise(vec3(at.x, SEA_LEVEL + 0.5 * ground, at.y), s, worldSeed(scene));
            top = max(top, there);

            // to the edge of the water, or to the lowest ground if there is none
            float way = there >= 0.0 ? r : mix(away, r, before / max(before - there, 0.001));

            // a wall is no beach: there the water splashes and falls back. Through a flat trough only some of the water gets, over dry ground little
            float shoal = max(there + 0.3, 0.0);
            float cost = top * (1.0 + 0.8 * smoothstep(0.7, 1.6, top / max(way, 0.5))) + 0.05 * way + (there > 0.0 ? 0.6 + 4.0 * there : 6.7 * shoal * shoal);
            sum += exp(-cost / SOFT);
            least = min(least, cost);
            before = max(there, 0.0);
            away = r;
        }
    }
    return sum > 0.0 ? max(-SOFT * log(sum), ground) : 99.0;
}

#endif
