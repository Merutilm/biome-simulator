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

/** m above the sea up to which the waves keep the ground damp. */
float shoreReach(float storm) { return 0.22 + 0.9 * storm; }

/** Share of the water in ground that the waves reach every now and then, away from the camera. above: m above the sea */
float meanDampness(float above, float storm) {
    float reach = shoreReach(storm);
    return 1.0 - smoothstep(reach, reach + 0.25, above);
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

/**
 * Ground beside the sea. x: how damp it is, y: the film that the last wave left on it, 0 .. 1.
 * above: m above the sea, chunkPos: relative to the chunk of the camera, distance: m from the camera
 */
vec2 shoreDampness(float above, vec3 chunkPos, float distance) {
    vec2 mean = vec2(meanDampness(above, stormLevel(scene)), 0.6 * smoothstep(-0.05, -0.4, above));
#ifdef NEAR_WATER_BINDING
    if (above > -0.4 && above < 3.0 && distance < SAND_REACH) {
        vec2 at = (0.5 * vec2(scene.cameraChunk.xz & 1) + chunkPos.xz * (SAND_TEXELS / float(NEAR_WATER_SIZE)));
        vec2 sand = textureLod(nearWater, vec3(at, float(SAND_LAYER)), 0.0).xy;

        // below 0: nothing known there
        if (sand.x >= 0.0) mean = mix(vec2(sand.x, max(0.6 * sand.y, mean.y)), mean, smoothstep(48.0, SAND_REACH, distance));
    }
#endif
    return mean;
}

#endif
