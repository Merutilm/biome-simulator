//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-27.
//
// Gerstner wave sum shared by water.vert (displacement, normal). Wind-driven sea states come with the weather (M7).

#ifndef WATER_WAVES_GLSL
#define WATER_WAVES_GLSL

const int WAVE_COUNT = 5;
// xy: direction (normalised in code), z: wavelength (m), w: amplitude (m)
const vec4 WAVES[WAVE_COUNT] = vec4[](vec4(1.0, 0.35, 23.0, 0.26), vec4(0.7, -0.6, 13.0, 0.15),
                                      vec4(-0.25, 1.0, 8.5, 0.09), vec4(0.9, 0.9, 5.3, 0.05),
                                      vec4(-0.8, 0.4, 3.1, 0.025));
const float WAVE_STEEPNESS = 0.55; // Q in [0, 1]: crest sharpness (shared by all waves, divided by their count)

// xz: horizontal sea-level position, t: time (s), amplitudeScale: distance fade.
// Returns the displacement; normal receives the surface normal.
vec3 gerstner(vec2 xz, float t, float amplitudeScale, out vec3 normal) {
    vec3 offset = vec3(0.0);
    vec3 n = vec3(0.0, 1.0, 0.0);
    for (int i = 0; i < WAVE_COUNT; ++i) {
        vec2 d = normalize(WAVES[i].xy);
        float k = 6.2831853 / WAVES[i].z;
        float a = WAVES[i].w * amplitudeScale;
        float omega = sqrt(9.81 * k); // deep water dispersion
        // steepness from the unfaded amplitude: the horizontal motion fades together with the height
        float q = WAVE_STEEPNESS / (k * WAVES[i].w * float(WAVE_COUNT));
        float theta = k * dot(d, xz) - omega * t + float(i) * 1.7;
        float c = cos(theta), s = sin(theta);
        offset += vec3(q * a * d.x * c, a * s, q * a * d.y * c);
        n -= vec3(d.x * k * a * c, q * k * a * s, d.y * k * a * c);
    }
    normal = normalize(n);
    return offset;
}

#ifdef DENSITY_GLSL
const float SHORE_PERIOD = 7.5; // s between two breakers
const float SHORE_DEPTH = 11.0; // m, deeper water has the waves of the open sea only

/** Wave at the shore: surface above the still water (m), how much of it is white. */
struct ShoreWave {
    float height;
    float foam;
};

/** 0 when a crest arrives, growing to 1 until the next one. depth: of the still water, < 0 on the beach. */
float shorePhase(vec2 xz, float depth, float t) {
    // waves slow down in shallow water: the crests bend until they run along the lines of equal depth, and close up
    float arrival = depth > 0.0 ? 10.6 * sqrt(depth) : 3.5 * depth;
    float ragged = 0.28 * gradientNoise(vec3(xz / 55.0, 1.5), 90u) + 0.08 * gradientNoise(vec3(xz / 9.0, 2.5), 91u);
    return fract((t + arrival) / SHORE_PERIOD + ragged);
}

/** m from trough to crest before the wave breaks: sets of higher and lower ones. */
float shoreSwell(vec2 xz, float t) {
    return 0.85 + 0.75 * gradientNoise(vec3(xz / 160.0, t / 23.0), 92u);
}

/**
 * Waves that rise on the shallow ground, break where they are higher than 0.8 of the depth and run up the beach. A
 * height field: steep fronts, no curling lip.
 */
ShoreWave shoreWave(vec2 xz, float depth, float t) {
    float psi = shorePhase(xz, depth, t);
    float swell = shoreSwell(xz, t) * (1.0 - smoothstep(2.5, SHORE_DEPTH, depth));
    float highest = depth > 0.0 ? 0.8 * depth + 0.4 : 0.4 * max(1.0 + depth / 0.55, 0.0);
    float breaking = smoothstep(0.6, 1.0, swell / max(highest, 0.05));
    float front = mix(0.40, 0.11, breaking);
    float profile = max(smoothstep(1.0 - front, 1.0, psi), exp(-4.5 * psi));
    ShoreWave wave;
    wave.height = min(swell, highest) * (profile - 0.25);

    // the front and the crest are white, behind them the foam dissolves
    // the water that runs up the beach is clear again
    wave.foam = breaking * mix(0.30, 1.0, smoothstep(-0.05, 0.5, depth)) * max(smoothstep(1.0 - 0.8 * front, 1.0 - 0.2 * front, psi), exp(-3.2 * psi));
    return wave;
}
#endif

#endif
