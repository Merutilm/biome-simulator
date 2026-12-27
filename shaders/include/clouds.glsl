//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-27.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// Cumulus layer (2.0 - 4.8 km above sea level), shared by the cloud raymarch (clouds.frag) and the cloud shadows in
// the surface shaders. Coverage: humidity climate field + a drifting 22 km weather noise; shape: 2.6 km base fbm with
// a cumulus height profile (flat bases, rounded tops), eroded by 480 m detail noise. Wind drifts everything.
// Includers: density.glsl (noise, climate) and scene_common.glsl first, SURFACE_BINDING defined (surface_cache.glsl).

#ifndef CLOUDS_GLSL
#define CLOUDS_GLSL

#include "surface_cache.glsl"
#include "wind.glsl"

const float CLOUD_BOTTOM = 2000.0;
const float CLOUD_TOP = 4800.0;
const float CLOUD_EXTINCTION = 0.04; // 1/m at density 1
const uint RENDER_NO_CLOUDS = 16u;
const uint RENDER_WEATHER_FOG = 512u;   // forced: valley fog (options, BIOME_SIM_WEATHER=fog)

/** m to add to a place to find the cloud over it at the time 0: they move with the wind that bends the trees. */
vec2 cloudWind(float t) { return -11.7 * t * WIND_DIRECTION; }

/** Showers: patches a few km wide that drift with the clouds, grow and die within the hour, 0 .. 1. Not in the driest places. */
float shower(vec2 xz, float humidity, float t, uint seed) {
    return smoothstep(0.26, 0.40, gradientNoise(vec3((xz + cloudWind(t) * 0.6) / 9000.0, t / 1500.0), seed + 302u)) *
           smoothstep(0.02, 0.15, humidity); // the humidity changes within a km: more of it would tear the patches
}

/** Without the bad weather of WeatherCycle. */
float fairCoverage(vec2 xz, float humidity, float t, uint seed) {
    float weather = fbm(vec3((xz + cloudWind(t) * 0.6) / 22000.0, 0.3), 3, seed + 301u);
    float coverage = clamp(-0.3 + 0.35 * humidity + 0.55 * weather, 0.0, 0.55); // broken cumulus, no full deck...
    return mix(coverage, 0.6, shower(xz, humidity, t, seed)); // ...but dark clouds where it rains
}

float cloudCoverage(vec2 xz, float humidity, float t, uint seed) {
    float coverage = fairCoverage(xz, humidity, t, seed);

    // bad weather closes the deck
    return max(coverage, mix(coverage, 0.9, smoothstep(0.0, 0.5, stormLevel(scene))));
}

float cloudCoverage(vec2 xz, float t, uint seed) {
    return cloudCoverage(xz, surfaceAt(xz).humidity, t, seed);
}

// rain / snow: under the densest cloud fields (or forced); 0 .. 1
float precipitation(vec2 xz, float humidity, float t, uint seed) {
    float coverage = clamp(fairCoverage(xz, humidity, t, seed), 0.0, 1.0);
    return max(smoothstep(0.47, 0.55, coverage), smoothstep(0.3, 0.6, stormLevel(scene)));
}

/**
 * How wet the rain of the last quarter of an hour left open ground, 0 .. 1: the showers are a function of the time,
 * what fell before is evaluated again instead of being stored.
 */
float rainWetness(vec2 xz, float humidity, float t, uint seed) {
    const int SAMPLES = 7;
    const float DRYING = 900.0;
    float wetness = stormWetness(scene);
    for (int i = 0; i < SAMPLES; ++i) {
        float age = float(i) / float(SAMPLES);
        wetness = max(wetness, precipitation(xz, humidity, t - age * DRYING, seed) * (1.0 - age * age));
    }
    return wetness;
}

const vec3 BLIZZARD_WIND = vec3(28.0, -2.5, 12.0); // m/s
const float BLIZZARD_DENSITY = 0.22; // driven snow (1/m): the eye reaches some 15 m
const float BLIZZARD_MAX_DEPTH = 4.0; // optical depth

/**
 * Blizzard at night on the snowfields of the mountains with hardly any trees, 0 .. 1. It blows under the clouds: the
 * weaker, the higher in their layer, and never above. It rises during dusk and dies down at dawn.
 * ground: height of the terrain (m), treeCover, temperature (deg C): there, height: of the viewer (m), sunY: sine of the
 * sun's elevation
 */
float blizzard(float ground, float treeCover, float temperature, float height, float sunY) {
    return smoothstep(-7.0, -11.0, temperature) * smoothstep(800.0, 1500.0, ground) * (1.0 - smoothstep(0.10, 0.30, treeCover)) *
           (1.0 - smoothstep(CLOUD_BOTTOM, CLOUD_TOP, height)) * (1.0 - smoothstep(-0.16, 0.0, sunY));
}

/** Density 0..1 (times CLOUD_EXTINCTION). detail: 2 = full (raymarch), 1 = shape only (shadows). */
float cloudDensity(vec3 p, float t, uint seed, float coverage, int detail) {
    float h = (p.y - CLOUD_BOTTOM) / (CLOUD_TOP - CLOUD_BOTTOM);
    if (h <= 0.0 || h >= 1.0 || coverage <= 0.01) return 0.0;
    float profile = smoothstep(0.0, 0.08, h) * smoothstep(1.0, 0.35, h) * (1.0 - 0.35 * h);
    vec2 w = cloudWind(t);
    vec3 q = p + vec3(w.x, 0.0, w.y);
    float shape = (fbm(q / vec3(2600.0, 1800.0, 2600.0), 3, seed + 302u) * 0.5 + 0.5) * profile;
    // distinct clouds with clear sky between: a narrow density ramp above a coverage-driven threshold (a wide ramp
    // turns the 2.8 km slab into an opaque grey veil)
    float threshold = 0.72 - 0.4 * coverage;
    float d = clamp((shape - threshold) / 0.12, 0.0, 1.0);
    if (detail > 1 && d > 0.0) {
        float fine = fbm(q / 420.0 + vec3(0.0, t * 0.004, 0.0), 3, seed + 303u) * 0.5 + 0.5;
        // erode the thin parts most (wispy edges, solid cores); billows on the tops
        d = clamp(d - (1.0 - d) * fine * 0.75 - 0.08 * fine * h, 0.0, 1.0);
    }
    return d * sqrt(d); // thin edges stay thin
}

// The shadow map: a point is looked up where its ray of the sun crosses the middle of the clouds (xz there).
const float CLOUD_SHADOW_HEIGHT = 0.5 * (CLOUD_BOTTOM + CLOUD_TOP);
const float CLOUD_SHADOW_MIN_SUN = 0.03; // sine of the elevation below which the clouds cast no shadow

vec2 cloudShadowPlane(vec3 p, vec3 sunDir) {
    return p.xz + sunDir.xz * ((CLOUD_SHADOW_HEIGHT - p.y) / max(sunDir.y, CLOUD_SHADOW_MIN_SUN));
}

/** Transmittance through the whole layer from p (at its bottom) toward the sun. */
float cloudTransmittance(vec3 p, vec3 sunDir) {
    float t1 = (CLOUD_TOP - CLOUD_BOTTOM) / max(sunDir.y, CLOUD_SHADOW_MIN_SUN);
    uint seed = uint(scene.cameraChunk.w);
    float time = scene.cameraFrac.w;
    float coverage = cloudCoverage(p.xz + sunDir.xz * (0.5 * t1), time, seed);
    if (coverage <= 0.01) return 1.0;
    const int STEPS = 4;
    float seg = t1 / float(STEPS);
    float tau = 0.0;
    for (int i = 0; i < STEPS; ++i) {
        tau += cloudDensity(p + sunDir * (seg * (float(i) + 0.5)), time, seed, coverage, 1) * seg * CLOUD_EXTINCTION;
    }
    return exp(-tau);
}

/** Direct-sun transmittance through the cloud layer above p (world position), from the shadow map. sunDir: KEY_DIR */
float cloudShadow(vec3 p, vec3 sunDir) {
    if ((cameraFlags(scene) & RENDER_NO_CLOUDS) != 0u || sunDir.y < CLOUD_SHADOW_MIN_SUN || p.y > CLOUD_TOP) return 1.0;
    vec2 q = cloudShadowPlane(p, sunDir);
    vec2 d = abs(q - cloudShadowPlane(cameraWorld(scene), sunDir));
    float distance = max(d.x, d.y);
    int level = distance < CLOUD_SHADOW_REACH * CLOUD_SHADOW_TEXEL[0] ? 0 : 1;
    float transmittance = textureLod(cloudShadowMap, vec3(fract((q / CLOUD_SHADOW_TEXEL[level] + 0.5) / float(SURFACE_SIZE)),
                                                          float(level)), 0.0).r;
    // no map beyond its last level (25 km)
    transmittance = mix(transmittance, 1.0, smoothstep(0.8, 1.0, distance / (CLOUD_SHADOW_REACH * CLOUD_SHADOW_TEXEL[1])));
    // inside of the layer only the part above
    if (p.y > CLOUD_BOTTOM) transmittance = pow(max(transmittance, 1e-6), (CLOUD_TOP - p.y) / (CLOUD_TOP - CLOUD_BOTTOM));
    // forward scattering keeps a little direct light under thin clouds
    return max(transmittance, 0.03);
}

#endif
