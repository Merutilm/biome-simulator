//
// Created by Claude Opus 5.6 on 2026-12-29.
//
// Where the clouds, the showers and the storms are: functions of the place and the time alone, for the sky and for the map.
// src/app/WeatherCycle.cpp has frontLevel, shower and fairCoverage, too.
// Includers: density.glsl (noise) and wind.glsl first.

#ifndef WEATHER_FIELDS_GLSL
#define WEATHER_FIELDS_GLSL

// m above the land without its mountains (cloudLift in clouds.glsl), also in src/app/Lightning.hpp
const float CLOUD_BOTTOM = 2000.0;
const float CLOUD_TOP = 4800.0;

// m, tops of the thunderclouds
const float TOWER_TOP = 12500.0;
const float CLOUD_EXTINCTION = 0.04; // 1/m at density 1

// m, ground from here on starts to keep the clouds away
const float CLOUDS_BLOCKED_FROM = CLOUD_BOTTOM - 600.0;

/** 0 .. 1, how much ground so many m above the land around it keeps the clouds away: they end in front of it. */
float cloudsBlocked(float height) { return smoothstep(CLOUDS_BLOCKED_FROM, CLOUD_BOTTOM + 300.0, height); }

/** m to add to a place to find the cloud over it at the time 0: they move with the wind that bends the trees. */
vec2 cloudWind(float t) { return -11.7 * t * WIND_DIRECTION; }

// how much wider than they once were the fields of clouds, the showers and the fronts are. A single cloud keeps its size.
// The humidity says where there are any, SPREAD in WeatherCycle.cpp
const float WEATHER_SPREAD = 2.5;

/** Share of the bad weather that gets to a place, 0 .. 1: none in the deserts. */
float moisture(float humidity) { return smoothstep(0.20, 0.38, humidity); }

/** What the showers are made of: the higher, the nearer to the middle of one. */
float showerField(vec2 xz, float t, uint seed) {
    return gradientNoise(vec3((xz + cloudWind(t) * 0.6) / (9000.0 * WEATHER_SPREAD), t / 1500.0), seed + 302u);
}

/** Showers: patches some 10 km wide that drift with the clouds, grow and die within the hour, 0 .. 1. Not in dry places. */
float shower(vec2 xz, float humidity, float t, uint seed) {
    return smoothstep(0.26, 0.40, showerField(xz, t, seed)) * moisture(humidity);
}

/** Without the bad weather of WeatherCycle. */
float fairCoverage(vec2 xz, float humidity, float t, uint seed) {
    float weather = fbm(vec3((xz + cloudWind(t) * 0.6) / (22000.0 * WEATHER_SPREAD), 0.3), 3, seed + 301u);
    float coverage = clamp(-0.3 + 0.35 * humidity + 0.55 * weather, 0.0, 0.55); // broken cumulus, no full deck...
    return mix(coverage, 0.6, shower(xz, humidity, t, seed)); // ...but dark clouds where it rains
}

/**
 * Fronts that drift with the clouds and bring clouds, rain (0.5) or a storm (1). Systems of some 250 km with fair weather
 * between them; within one lie cells of 12 .. 75 km, bent by the system, which live a quarter of an hour.
 */
float frontLevel(vec2 xz, float humidity, float t, uint seed) {
    vec2 at = xz + cloudWind(t) * 0.6;
    float system = gradientNoise(vec3(at / (85000.0 * WEATHER_SPREAD), t / 4000.0), seed + 304u);
    vec2 bent = at + system * WEATHER_SPREAD * vec2(38000.0, -27000.0);
    float front = 0.75 * system + 0.55 * gradientNoise(vec3(bent / (21000.0 * WEATHER_SPREAD), t / 1000.0), seed + 305u) +
                  0.25 * gradientNoise(vec3(bent / (7300.0 * WEATHER_SPREAD), t / 700.0), seed + 306u);

    // where the wind climbs a mountain range it rains more often and harder: climateHumidity knows it
    float more = 0.20 * smoothstep(0.75, 1.0, humidity);
    return smoothstep(0.05 - more, 0.42 - more, front) * moisture(humidity);
}

/** Bad weather closes the deck. */
float stormyCoverage(float coverage, float storm) { return max(coverage, mix(coverage, 0.9, smoothstep(0.0, 0.5, storm))); }

/** m, how high the clouds reach at a level of the weather (stormAt): in the heart of a storm they grow into towers. Also in Lightning. */
float cloudTop(float storm) { return mix(CLOUD_TOP, TOWER_TOP, smoothstep(0.55, 0.95, storm)); }

/** 0 .. 1, how much of a thundercloud a cloud with this top is. */
float towering(float top) { return (top - CLOUD_TOP) / (TOWER_TOP - CLOUD_TOP); }

/**
 * 1, 0 where mountains stand in the way: the clouds do not reach into the ground but end in front of it. A thundercloud closes
 * again above a mountain, the higher the farther up its slope: ended by the line where its bottom meets the ground alone, it
 * would stand there as a wall of 10 km.
 * ground: m, cloudGround, height: m, of the cloud in cloudSpace, top: cloudTop
 */
float cloudRoom(float ground, float height, float top) {
    return 1.0 - cloudsBlocked(ground - 0.75 * towering(top) * max(height - CLOUD_BOTTOM, 0.0));
}

/**
 * Density 0..1 (times CLOUD_EXTINCTION). p.y: height above cloudLift, top: cloudTop, room: cloudRoom. detail: 2 = full (raymarch),
 * 1 = shape only (shadows).
 */
float cloudDensity(vec3 p, float t, uint seed, float coverage, float top, float room, int detail) {
    float h = (p.y - CLOUD_BOTTOM) / (top - CLOUD_BOTTOM);
    if (h <= 0.0 || h >= 1.0 || coverage <= 0.01 || room <= 0.0) return 0.0;
    float tower = towering(top);
    vec2 w = cloudWind(t);
    vec3 q = p + vec3(w.x, 0.0, w.y);
    float billows = fbm(q / vec3(2600.0, 1800.0, 2600.0), 3, seed + 302u) * 0.5 + 0.5;

    // the billows stand out of the top and the sides of a tower
    h = clamp(h + tower * 0.9 * (0.5 - billows) * smoothstep(0.1, 0.4, h), 0.0, 1.0);

    // a cumulus is round on top, a tower is thick all the way up, narrower in the middle, and spreads into an anvil
    float rounded = smoothstep(1.0, 0.35, h) * (1.0 - 0.35 * h);
    float column = smoothstep(1.0, 0.9, h) * (1.0 - 0.28 * smoothstep(0.1, 0.45, h) + 0.24 * smoothstep(0.65, 0.85, h));
    float profile = smoothstep(0.0, 0.08, h) * mix(rounded, column, tower);
    float shape = billows * profile;
    // distinct clouds with clear sky between: a narrow density ramp above a coverage-driven threshold (a wide ramp
    // turns the 2.8 km slab into an opaque grey veil)
    // A tower is one body: its billows lie on the outside only
    // Toward a mountain the billows get smaller and part, so that no cut edge follows the line of the ground
    float threshold = 0.72 - 0.4 * coverage - 0.10 * tower + 0.35 * (1.0 - room);
    float d = clamp((shape - threshold) / 0.12, 0.0, 1.0);
    if (detail > 1 && d > 0.0) {
        float fine = fbm(q / 420.0 + vec3(0.0, t * 0.004, 0.0), 3, seed + 303u) * 0.5 + 0.5;
        // erode the thin parts most (wispy edges, solid cores); billows on the tops
        d = clamp(d - (1.0 - d) * fine * 0.75 - 0.08 * fine * h, 0.0, 1.0);
    }
    return d * sqrt(d) * smoothstep(0.0, 0.3, room); // thin edges stay thin
}

#endif
