//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Rare things of the night sky: shooting stars, and the ring that thin ice clouds draw around the moon. Both follow from the
// running time alone, nothing is stored. Includers: scene_common.glsl and wind.glsl first.

#ifndef NIGHT_EVENTS_GLSL
#define NIGHT_EVENTS_GLSL

/** One shooting star. It starts at from and moves toward along (unit length, at a right angle to from). */
struct Meteor {
    vec3 from;
    vec3 along;

    // rad, way it glows
    float reach;

    // s since its start, below 0: not yet
    float since;

    // s, how long it moves
    float duration;

    // 0: none
    float bright;

    // s until its trail has faded to a third
    float tail;
};

// s, in each of these at most one appears
const float METEOR_EPOCH = 9.0;
const float METEOR_SHARE = 0.225;

/** The shooting star of the moment, over the whole sky one in about 40 s. */
Meteor meteorAt(float time, uint seed) {
    int epoch = int(floor(time / METEOR_EPOCH));
    ivec2 lot = ivec2(epoch * 16, int(seed & 0xFFFFFu));
    float u[8];
    for (int i = 0; i < 8; ++i) u[i] = windHash(lot + ivec2(i, 0));
    Meteor m;

    // seen from below they are spread evenly over the area, but most of it lies near the horizon, in the haze
    float up = mix(0.2, 0.92, u[1]), azimuth = 2.0 * PI * u[2];
    m.from = vec3(cos(azimuth) * sqrt(1.0 - up * up), up, sin(azimuth) * sqrt(1.0 - up * up));

    // downward, or at least not up
    vec3 side = normalize(cross(m.from, vec3(0.0, 1.0, 0.0))), down = cross(side, m.from);
    down *= down.y > 0.0 ? -1.0 : 1.0;
    float turn = PI * (u[3] - 0.5) * 0.95;
    m.along = down * cos(turn) + side * sin(turn);
    m.reach = radians(mix(5.0, 20.0, u[4] * u[4]));
    m.duration = mix(0.35, 0.9, u[5]) * mix(0.8, 1.2, u[4]);
    m.since = time - (float(epoch) + 0.6 * u[6]) * METEOR_EPOCH;

    // one in 20 is a bright one with a trail that stays
    float fire = smoothstep(0.93, 1.0, u[7]);
    m.bright = u[0] < METEOR_SHARE ? mix(0.25, 0.6, u[7] * u[7]) + 1.8 * fire : 0.0;
    m.tail = mix(0.16, 0.6, fire);
    return m;
}

/** Light of a shooting star along dir. pixel: rad, size of a pixel */
vec3 meteorLight(vec3 dir, Meteor m, float pixel) {
    float beside = dot(dir, cross(m.from, m.along));
    float s = atan(dot(dir, m.along), dot(dir, m.from)) / m.reach;
    if (abs(beside) > 6.0 * pixel || s < 0.0 || s > 1.0) return vec3(0.0);

    // s since its head was here; the light swells, flares up shortly before the end and goes out
    float passed = m.since - s * m.duration;
    if (passed < 0.0) return vec3(0.0);
    float swell = smoothstep(0.0, 0.35, s) * (1.0 - smoothstep(0.88, 1.0, s)) * (0.55 + 0.45 * smoothstep(0.4, 0.85, s));
    float age = passed / m.tail, width = pixel * mix(1.05, 0.5, min(1.3 * age, 1.0));
    vec3 tint = mix(vec3(0.80, 1.0, 0.90), vec3(1.0, 0.80, 0.58), min(1.4 * age, 1.0));
    return tint * m.bright * swell * exp(-age) * exp(-0.5 * beside * beside / (width * width));
}

/** Thin ice clouds before the moon, 0 .. 1: now and then in a clear night, and while bad weather draws near. */
float moonVeil(SkyLight l, float storm, float time, uint seed) {
    float share = 0.5 - 0.5 * dot(l.sunDir, l.moonDir);
    float drifting = smoothstep(0.60, 0.74, windNoise(vec2(time / 900.0, float(seed & 0xFFFu) + 0.5)));
    float ice = max(smoothstep(0.02, 0.15, storm), drifting) * (1.0 - smoothstep(0.35, 0.6, storm));

    // the ring needs a bright moon that stands well above the horizon
    return ice * smoothstep(0.55, 0.75, share) * smoothstep(0.14, 0.34, l.moonDir.y) * nightFactor(l.sunDir);
}

/** The ring of 22 degrees around the moon, as a share to add to the light of the sky: sharp and reddish inside, fading outward. */
vec3 moonHalo(vec3 dir, vec3 moonDir, float veil, float time) {
    float c = dot(dir, moonDir);

    // from 40 degrees on nothing is left
    if (veil <= 0.0 || c < 0.766) return vec3(0.0);
    float a = degrees(acos(min(c, 1.0)));
    vec3 edge = vec3(21.3, 21.6, 21.9);
    vec3 ring = smoothstep(edge - 0.7, edge + 0.6, vec3(a)) * exp(-max(vec3(a) - edge, vec3(0.0)) / 3.2);

    // streaks of the ice cloud, drawn out along the wind
    vec2 deck = dir.xz / (dir.y + 0.15) * 2.2 - WIND_DIRECTION * time * 0.004;
    vec2 streak = vec2(dot(deck, WIND_DIRECTION), 4.0 * dot(deck, vec2(-WIND_DIRECTION.y, WIND_DIRECTION.x)));
    float fibres = 0.6 * windNoise(streak) + 0.4 * windNoise(streak * 2.7 + 5.3);
    float near = exp(-a / 7.0);
    return veil * (0.30 * ring * mix(0.3, 1.2, fibres) + 0.10 * near - 0.05 * smoothstep(9.0, 15.0, a) * (1.0 - smoothstep(19.0, 21.6, a)));
}

/** The coloured glow of thin water clouds around the moon, along dir: a white disc with a brown rim. 0 beyond 6 degrees. */
vec3 moonCorona(vec3 dir, vec3 moonDir) {
    float c = dot(dir, moonDir);
    if (c < 0.9945) return vec3(0.0);
    float a = degrees(sqrt(max(2.0 - 2.0 * c, 0.0)));
    float disc = a / 1.3, rim = (a - 2.6) / 0.75;
    return vec3(0.80, 0.90, 1.0) * exp(-disc * disc) + vec3(1.0, 0.62, 0.36) * 0.35 * exp(-rim * rim);
}

#endif
