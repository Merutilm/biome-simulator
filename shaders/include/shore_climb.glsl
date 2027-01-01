//
// Created by Claude Opus 5.6 on 2027-01-01.
//
// How high a wave has to climb to get to a place on the beach. Needs `scene`, density.glsl and surface_cache.glsl with SURFACE_BINDING.

#ifndef SHORE_CLIMB_GLSL
#define SHORE_CLIMB_GLSL

/**
 * m above the sea: over the lowest ridge before the place, and the way takes some of the force, so that no water stands in the hollows
 * behind a dune. 99: no sea near it. ground: m above the sea, as it is drawn. shore_climb in Breakers.hpp
 */
float shoreClimb(vec2 xz, float ground) {
    if (ground <= 0.0) return 0.0;
    float least = 99.0;
    int level = surfaceLevel(xz);
    [[dont_unroll]] for (int k = 0; k < 6; ++k) {
        float angle = 1.0472 * float(k), top = ground, before = ground, away = 0.0;
        bool open = false;
        [[dont_unroll]] for (float r = 3.0; r < 35.0 && !open; r = 1.45 * r + 2.6) {
            vec2 at = xz + r * vec2(cos(angle), sin(angle));
            SurfaceSample s = surfaceAt(at, level);
            float there = s.height - SEA_LEVEL;
            if (abs(there) < 9.0) there += groundNoise(vec3(at.x, SEA_LEVEL + 0.5 * ground, at.y), s, worldSeed(scene));
            top = max(top, there);

            // through a flat trough only some of the water gets
            open = there < -0.3;
            if (there < 0.0) {
                // a wall is no beach: there the water splashes and falls back
                float way = mix(away, r, before / (before - there));
                least = min(least, top * (1.0 + 0.8 * smoothstep(0.7, 1.6, top / max(way, 0.5))) + 0.05 * way + 4.0 * max(there + 0.3, 0.0));
            }
            before = max(there, 0.0);
            away = r;
        }
    }
    return least;
}

#endif
