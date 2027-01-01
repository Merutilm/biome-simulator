//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-27.
//
// Cumulus layer (2.0 - 4.8 km above the land: higher over a plateau, with gaps where mountains reach into it), shared by the
// cloud raymarch (clouds.frag) and the cloud shadows in the surface shaders. In the heart of a storm it towers up to 12.5 km
// (cloudTop). Coverage: humidity climate field + a drifting 55 km weather noise; shape: 2.6 km base fbm with a cumulus height
// profile (flat bases, rounded tops), eroded by 480 m detail noise. Wind drifts everything.
// Includers: density.glsl (noise, climate) and scene_common.glsl first, SURFACE_BINDING defined (surface_cache.glsl).

#ifndef CLOUDS_GLSL
#define CLOUDS_GLSL

#include "surface_cache.glsl"
#include "wind.glsl"
#include "weather_fields.glsl"

const uint RENDER_NO_CLOUDS = 16u;
const uint RENDER_FRONTS = 256u;             // bad weather comes and goes from place to place (frontLevel)
const uint RENDER_STORM_EVERYWHERE = 1u << 23; // forced in the options
const uint RENDER_WEATHER_FOG = 512u;   // forced: valley fog (options, BIOME_SIM_WEATHER=fog)

/** m by which the plateaus raise the layer of the clouds over xz. */
float cloudLift(vec2 xz) { return max(landLevel(xz), 0.0); }

/** p with its height above the lift and the round Earth: there the layer lies between CLOUD_BOTTOM and CLOUD_TOP everywhere. */
vec3 cloudSpace(vec3 p) {
    return vec3(p.x, p.y - cloudLift(p.xz) + earthDrop(distance(p.xz, cameraWorld(scene).xz)), p.z);
}

/** m, height of the ground over xz in cloudSpace, for cloudRoom. lift: cloudLift there */
float cloudGround(vec2 xz, float lift) {
    // always the coarsest level: the same clouds from everywhere
    return surfaceHeight(xz, SURFACE_LEVELS - 1) - lift;
}

/** Bad weather at a place, 0 none, 0.5 rain, 1 storm; stormLevel(scene) is that at the camera, none above the clouds. */
float stormAt(vec2 xz, float humidity, float t, uint seed) {
    if ((cameraFlags(scene) & RENDER_STORM_EVERYWHERE) != 0u) return 1.0;
    return (cameraFlags(scene) & RENDER_FRONTS) != 0u ? frontLevel(xz, humidity, t, seed) : 0.0;
}

/** stormAt from the map, which reaches 51 km. */
float stormMap(vec2 xz) {
    return textureLod(cloudShadowMap, vec3(fract((xz / RAIN_VEIL_TEXEL + 0.5) / float(SURFACE_SIZE)), float(STORM_LAYER)), 0.0).r;
}

/** stormAt for the clouds in the sky: from the map where it reaches. */
float stormAround(vec2 xz, float humidity, float t, uint seed) {
    vec2 d = abs(xz - cameraWorld(scene).xz);
    if (max(d.x, d.y) > RAIN_REACH * RAIN_VEIL_TEXEL) return stormAt(xz, humidity, t, seed);
    return stormMap(xz);
}

/** Rain of a shower, 0 .. 1, at a coverage (fairCoverage): under the densest clouds only. */
float showerRain(float coverage) { return smoothstep(0.47, 0.55, coverage); }

/** top: m, cloudTop there */
float cloudCoverage(vec2 xz, float t, uint seed, out float top) {
    float humidity = humidityAt(xz);
    float coverage = fairCoverage(xz, humidity, t, seed);

    // rain falls from a closed deck
    coverage = mix(coverage, 0.85, showerRain(coverage));
    float storm = stormAround(xz, humidity, t, seed);
    top = cloudTop(storm);
    return stormyCoverage(coverage, storm);
}

/** Whether there may be thunderclouds. */
bool stormy() { return (cameraFlags(scene) & (RENDER_STORM_EVERYWHERE | RENDER_FRONTS)) != 0u; }

// rain / snow: under the densest cloud fields (or forced); 0 .. 1
float precipitation(vec2 xz, float humidity, float t, uint seed) {
    float coverage = clamp(fairCoverage(xz, humidity, t, seed), 0.0, 1.0);
    return max(showerRain(coverage), smoothstep(0.3, 0.6, stormAt(xz, humidity, t, seed)));
}

/**
 * precipitation as it is seen from afar: from the border of a shower it grows over some kilometres, and there it hangs in single
 * strands. A steep border would stand in the landscape like a wall.
 */
float rainVeil(vec2 xz, float humidity, float t, uint seed) {
    float rain = precipitation(xz, humidity, t, seed);
    if (rain <= 0.0) return 0.0;
    float by = shower(xz, humidity, t, seed);

    // the clouds without the shower
    float fair = by < 0.99 ? (fairCoverage(xz, humidity, t, seed) - 0.6 * by) / (1.0 - by) : 0.0;
    float heart = max(smoothstep(0.31, 0.50, showerField(xz, t, seed)) * by, max(showerRain(fair), smoothstep(0.35, 0.75, stormAt(xz, humidity, t, seed))));
    vec2 drift = xz + 0.6 * cloudWind(t);
    float strands = 0.45 * windNoise(drift / 4300.0 + 5.9) + 0.35 * windNoise(drift / 1700.0 + 3.1) + 0.2 * windNoise(drift / 610.0 + 9.7);
    float falls = clamp(1.9 * heart - 0.9 * strands, 0.0, 1.0);

    // kilometres of thin rain hide as much as some hundred metres of thick rain: only a slow beginning is seen as a soft border
    return rain * falls * falls;
}

/**
 * How wet the rain of the last quarter of an hour left open ground, 0 .. 1: the showers are a function of the time,
 * what fell before is evaluated again instead of being stored.
 */
float rainWetness(vec2 xz, float humidity, float t, uint seed) {
    const int SAMPLES = 7;
    const float DRYING = 900.0;
    float wetness = (cameraFlags(scene) & RENDER_STORM_EVERYWHERE) != 0u ? stormWetness(scene) : 0.0;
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
 * ground: height of the terrain (m), treeCover, temperature (deg C): there, height: of the viewer (m, cloudSpace), sunY: sine of the
 * sun's elevation
 */
float blizzard(float ground, float treeCover, float temperature, float height, float sunY) {
    return smoothstep(-7.0, -11.0, temperature) * smoothstep(800.0, 1500.0, ground) * (1.0 - smoothstep(0.10, 0.30, treeCover)) *
           (1.0 - smoothstep(CLOUD_BOTTOM, CLOUD_TOP, height)) * (1.0 - smoothstep(-0.16, 0.0, sunY));
}

// The shadow map: a point is looked up where its ray of the sun crosses the middle of the clouds (xz there).
const float CLOUD_SHADOW_HEIGHT = 0.5 * (CLOUD_BOTTOM + CLOUD_TOP);
const float CLOUD_SHADOW_MIN_SUN = 0.03; // sine of the elevation below which the clouds cast no shadow

vec2 cloudShadowPlane(vec3 p, vec3 sunDir) {
    return p.xz + sunDir.xz * ((CLOUD_SHADOW_HEIGHT - p.y) / max(sunDir.y, CLOUD_SHADOW_MIN_SUN));
}

/** Transmittance through the whole layer from p (cloudSpace, at its bottom) toward the sun. */
float cloudTransmittance(vec3 p, vec3 sunDir) {
    float t1 = (CLOUD_TOP - CLOUD_BOTTOM) / max(sunDir.y, CLOUD_SHADOW_MIN_SUN);
    uint seed = worldSeed(scene);
    float time = scene.cameraFrac.w;
    vec2 middle = p.xz + sunDir.xz * (0.5 * t1);
    float top, coverage = cloudCoverage(middle, time, seed, top);
    float ground = coverage <= 0.01 ? 1e5 : cloudGround(middle, cloudLift(middle));
    if (cloudRoom(ground, top, top) <= 0.0) return 1.0;
    const int STEPS = 4;
    t1 *= (top - CLOUD_BOTTOM) / (CLOUD_TOP - CLOUD_BOTTOM);
    float seg = t1 / float(STEPS);
    float tau = 0.0;
    for (int i = 0; i < STEPS; ++i) {
        vec3 at = p + sunDir * (seg * (float(i) + 0.5));
        tau += cloudDensity(at, time, seed, coverage, top, cloudRoom(ground, at.y, top), 1) * seg * CLOUD_EXTINCTION;
    }
    return exp(-tau);
}

/** Direct-sun transmittance through the cloud layer above p (world position), from the shadow map. sunDir: KEY_DIR */
float cloudShadow(vec3 p, vec3 sunDir) {
    if ((cameraFlags(scene) & RENDER_NO_CLOUDS) != 0u || sunDir.y < CLOUD_SHADOW_MIN_SUN) return 1.0;
    float height = p.y - cloudLift(p.xz);
    if (height > TOWER_TOP) return 1.0;
    vec2 q = cloudShadowPlane(p, sunDir);
    vec2 d = abs(q - cloudShadowPlane(cameraWorld(scene), sunDir));
    float distance = max(d.x, d.y);
    int level = distance < CLOUD_SHADOW_REACH * CLOUD_SHADOW_TEXEL[0] ? 0 : 1;
    float transmittance = textureLod(cloudShadowMap, vec3(fract((q / CLOUD_SHADOW_TEXEL[level] + 0.5) / float(SURFACE_SIZE)),
                                                          float(level)), 0.0).r;
    // no map beyond its last level (25 km)
    transmittance = mix(transmittance, 1.0, smoothstep(0.8, 1.0, distance / (CLOUD_SHADOW_REACH * CLOUD_SHADOW_TEXEL[1])));

    // forward scattering keeps a little direct light under thin clouds
    float scattered = 0.03;

    // inside of the layer only the part above, which is most of a thundercloud even high up on a mountain
    if (height > CLOUD_BOTTOM) {
        float top = stormy() ? cloudTop(stormMap(q)) : CLOUD_TOP;
        transmittance = pow(max(transmittance, 1e-6), max(top - height, 0.0) / (top - CLOUD_BOTTOM));

        // the thundercloud around a mountain scatters the light down to it, the more the higher up: no black snow in front of it
        scattered += 0.5 * towering(top) * smoothstep(0.0, 0.4, (height - CLOUD_BOTTOM) / (top - CLOUD_BOTTOM));
    }
    return max(transmittance, scattered);
}

/**
 * Share of the light of the sun that gets to p (world) past the clouds and the mountains beyond the chunks, which no shadow ray
 * meets. sunDir: KEY_DIR
 */
float distantShadow(vec3 p, vec3 sunDir) {
    vec2 d = abs(p.xz - cameraWorld(scene).xz);
    float lit = 1.0;
    if ((cameraFlags(scene) & RENDER_NO_SHADOWS) == 0u && max(d.x, d.y) < RAIN_REACH * RAIN_TEXEL) {
        const float EDGE = 14.0;
        vec2 uv = fract((p.xz / RAIN_TEXEL + 0.5) / float(SURFACE_SIZE));
        lit = smoothstep(0.0, EDGE, p.y - textureLod(cloudShadowMap, vec3(uv, float(FAR_SHADOW_LAYER)), 0.0).r);
    }
    return lit > 0.0 ? lit * cloudShadow(p, sunDir) : 0.0;
}

#endif
