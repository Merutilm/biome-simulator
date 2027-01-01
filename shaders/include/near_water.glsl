//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Traces of the water around the camera, NearWater: rings, wakes, the water around stones and the sand that the waves wet.
// Needs scene_common.glsl and `scene`; NEAR_WATER_BINDING: with the texture, else only the mean state of the sand.

#ifndef NEAR_WATER_GLSL
#define NEAR_WATER_GLSL

// NearWater::SIZE: texels per side
const int NEAR_WATER_SIZE = 512;

// texels per m of the ripples and of the sand. Whole numbers of windows (32 m, 128 m) fit into chunks or chunks into them
const float RIPPLE_TEXELS = 16.0;
const float SAND_TEXELS = 4.0;

// layers: 0 and 1 the state of the ripples in turns, what the shaders read of them, the sand
const int RIPPLE_SLOPES = 2;
const int SAND_LAYER = 3;

// m from the camera at which the ripples have faded, and the sand is in its mean state
const float RIPPLE_REACH = 15.5;
const float SAND_REACH = 62.0;

/** How far the waves of the sea wet the ground: Breakers::getTrace. */
struct ShoreTrace {
    // m above the sea that they reach now
    float reach;

    // m that they reached in the storm before, and how damp the ground is still up there, 0 .. 1
    float line;
    float damp;
};

/** Share of the waves that frost leaves at a shore, none where the sea freezes: shore_thaw in Breakers.hpp. temperature: of the air at the level of the sea */
float shoreThaw(float temperature) { return smoothstep(-7.0, -5.0, temperature); }

/** The same on ground that frost keeps the waves from. left: shoreThaw */
ShoreTrace frozenTrace(ShoreTrace trace, float left) { return ShoreTrace(left * trace.reach, left * trace.line, trace.damp); }

/** Without the buffer that tells it: as if the sea had always been like this. */
ShoreTrace shoreTraceNow(float storm) { return ShoreTrace(shoreReach(smoothstep(0.55, 1.0, storm)), 0.0, 0.0); }

/** Share of the water in ground that the waves reach every now and then. climb: m above the sea, shoreClimb where it is known */
float meanDampness(float climb, ShoreTrace trace) {
    float now = 1.0 - smoothstep(0.75 * trace.reach, 1.06 * trace.reach + 0.04, climb);

    // what the storm has left dries from above
    float before = clamp(1.3 * trace.damp - 0.3 * climb / max(trace.line, 0.1), 0.0, 1.0) * (1.0 - smoothstep(0.75 * trace.line, 1.06 * trace.line + 0.04, climb));
    return max(now, before);
}

// s: the sand remembers the last wave as exp(-time / this)
const float SAND_MEMORY = 40.0;

/**
 * value, 0 .. 1, as the texture of 16 bit can hold it, rounded up or down by chance: the graphics card cuts the rest off, and the sand, which
 * changes by less than that at each step, dried and forgot too fast, the more so the more pictures per second. dice: 0 .. 1, another one each time
 */
float storedShare(float value, float dice) {
    if (value < 1e-4) return 0.0;
    int exponent;
    frexp(value, exponent);
    float unit = ldexp(1.0, exponent - 11);
    return unit * floor(value / unit + dice);
}

#ifdef NEAR_WATER_BINDING
layout (set = 0, binding = NEAR_WATER_BINDING) uniform sampler2DArray nearWater;

/** xy: slope of the ripples, z: foam 0 .. 1. chunkPos: relative to the chunk of the camera, distance: m from the camera */
vec3 nearRipple(vec3 chunkPos, float distance) {
    if (distance > RIPPLE_REACH) return vec3(0.0);
    vec3 ripple = textureLod(nearWater, vec3(chunkPos.xz * (RIPPLE_TEXELS / float(NEAR_WATER_SIZE)), float(RIPPLE_SLOPES)), 0.0).xyz;

    // steeper than 25 degrees it would mirror the sky like a wall
    ripple.xy /= sqrt(1.0 + 4.5 * dot(ripple.xy, ripple.xy));
    return ripple;
}

/** shoreClimb as the sand remembers it, within SAND_REACH of the camera; < 0: nothing known there. chunkXZ: relative to the chunk of the camera */
float knownClimb(vec2 chunkXZ) {
    vec2 at = 0.5 * vec2(scene.cameraChunk.xz & 1) + chunkXZ * (SAND_TEXELS / float(NEAR_WATER_SIZE));
    vec4 sand = textureLod(nearWater, vec3(at, float(SAND_LAYER)), 0.0);
    return sand.r < 0.0 ? -1.0 : max(sand.a, 0.0);
}

/** Factor of the direct light on the ground under the ripples, which gather it like lenses. depth: m of water above, as nearRipple */
float rippleLight(vec3 chunkPos, float depth, vec3 lightDir, float distance) {
    if (distance > RIPPLE_REACH || depth <= 0.0) return 1.0;

    // back along the light in the water to where it entered
    vec2 along = lightDir.xz / 1.33;
    vec2 at = chunkPos.xz + along / sqrt(max(1.0 - dot(along, along), 0.2)) * depth;
    float curved = textureLod(nearWater, vec3(at * (RIPPLE_TEXELS / float(NEAR_WATER_SIZE)), float(RIPPLE_SLOPES)), 0.0).w;
    return clamp(1.0 - 0.3 * min(depth, 1.5) * curved, 0.35, 2.5);
}
#else
float rippleLight(vec3 chunkPos, float depth, vec3 lightDir, float distance) { return 1.0; }
#endif

#ifdef SURFACE_BINDING
/** 0 far from the sea .. 1 beside it: low ground behind the dunes stays dry. From the base height alone, which the noise moves by metres. */
float besideSea(vec2 xz) {
    int level = surfaceLevel(xz);
    float least = 1e9;
    [[dont_unroll]] for (int k = 0; k < 4; ++k) {
        float a = 1.5708 * float(k) + 0.6;
        least = min(least, surfaceHeight(xz + 14.0 * vec2(cos(a), sin(a)), level));
    }
    return smoothstep(1.5, -0.5, least - SEA_LEVEL);
}
#endif

/**
 * Ground beside the sea. x: how damp it is, y: the film that the last wave left on it, 0 .. 1, z: s since that wave.
 * p: world, chunkPos: relative to the chunk of the camera, distance: m from the camera
 */
vec3 shoreDampness(vec3 p, vec3 chunkPos, float distance, ShoreTrace trace) {
    float above = p.y - SEA_LEVEL, film = 0.6 * smoothstep(-0.05, -0.4, above), share = 0.0;
    vec3 near = vec3(0.0);
#ifdef NEAR_WATER_BINDING
    if (above > -0.4 && above < 4.0 && distance < SAND_REACH) {
        vec2 at = (0.5 * vec2(scene.cameraChunk.xz & 1) + chunkPos.xz * (SAND_TEXELS / float(NEAR_WATER_SIZE)));
        vec2 sand = textureLod(nearWater, vec3(at, float(SAND_LAYER)), 0.0).xy;

        // below 0: nothing known there. The film drains within some seconds
        if (sand.x >= 0.0) {
            share = 1.0 - smoothstep(48.0, SAND_REACH, distance);
            near = vec3(sand.x, max(0.6 * smoothstep(0.86, 1.0, sand.y), film), -SAND_MEMORY * log(max(sand.y, 1e-6)));
        }
    }
#endif
    if (share >= 1.0) return near;
    float mean = above > max(trace.reach, trace.line) + 0.1 ? 0.0 : meanDampness(above, trace);
#ifdef SURFACE_BINDING
    if (mean > 0.0 && above > 0.5) mean *= besideSea(p.xz);
#endif

    // s, about: between two waves, or since the storm that has wet it
    float since = mean <= 0.0 ? 1e6 : above < 0.9 * trace.reach ? 10.0 : 10.0 + 200.0 * (1.0 - trace.damp);
    return above < -0.1 ? vec3(mix(vec2(mean, film), near.xy, share), 0.0) : mix(vec3(mean, film, since), near, share);
}

#endif
