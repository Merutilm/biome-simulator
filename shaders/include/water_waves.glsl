//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-27.
//
// Gerstner wave sum shared by water.vert (displacement, normal). In a storm the long waves of STORM_WAVES come on top.

#ifndef WATER_WAVES_GLSL
#define WATER_WAVES_GLSL

const int WAVE_COUNT = 5;
// xy: direction (normalised in code), z: wavelength (m), w: amplitude (m); SWELL in SeaWaves.hpp
const vec4 WAVES[WAVE_COUNT] = vec4[](vec4(1.0, 0.35, 23.0, 0.26), vec4(0.7, -0.6, 13.0, 0.15),
                                      vec4(-0.25, 1.0, 8.5, 0.09), vec4(0.9, 0.9, 5.3, 0.05),
                                      vec4(-0.8, 0.4, 3.1, 0.025));
const float WAVE_STEEPNESS = 0.55; // Q in [0, 1]: crest sharpness (shared by all waves, divided by their count)

// STORM_SEA in SeaWaves.hpp: up to 15 m from trough to crest
const int STORM_WAVE_COUNT = 6;
const vec4 STORM_WAVES[STORM_WAVE_COUNT] = vec4[](vec4(0.80, 0.60, 270.0, 4.0), vec4(0.95, 0.30, 165.0, 2.5),
                                                  vec4(0.50, 0.87, 101.0, 1.5), vec4(0.99, -0.10, 63.0, 0.85),
                                                  vec4(0.20, 0.98, 39.0, 0.50), vec4(0.72, 0.69, 24.0, 0.30));
const float STORM_STEEPNESS = 0.85;

/** Displacement of the water and the slope of its surface, summed over the waves (addWave). */
struct WaveSum {
    vec3 offset;
    vec3 normal;
};

/** Adds one Gerstner wave. scale: share of its amplitude; steepness: Q over the number of waves; phase: at the origin. */
void addWave(inout WaveSum sum, vec4 wave, float scale, float steepness, float phase, vec2 xz, float t) {
    vec2 d = normalize(wave.xy);
    float k = 6.2831853 / wave.z;
    float a = wave.w * scale;

    // deep water dispersion
    float omega = sqrt(9.81 * k);

    // steepness from the full amplitude: the horizontal motion fades together with the height
    float q = steepness / (k * wave.w);
    float theta = k * dot(d, xz) - omega * t + phase;
    float c = cos(theta), s = sin(theta);
    sum.offset += vec3(q * a * d.x * c, a * s, q * a * d.y * c);
    sum.normal -= vec3(d.x * k * a * c, q * k * a * s, d.y * k * a * c);
}

/** Share of the storm waves that shallow water leaves: they break when higher than 0.8 of the depth; storm_share. */
float stormShare(float depth, float sea) {
    return sea * min(1.0, 0.055 * max(depth - 1.0, 0.0) / max(sea, 0.05));
}

/**
 * Waves of the open sea. xz: horizontal sea-level position, t: time (s), swell: share of the everyday waves,
 * storm: stormShare, distance: from the camera (m), each wave of the storm ends where the grid gets too coarse for it.
 */
WaveSum seaWaves(vec2 xz, float t, float swell, float storm, float distance) {
    WaveSum sum = WaveSum(vec3(0.0), vec3(0.0, 1.0, 0.0));
    [[dont_unroll]] for (int i = 0; i < WAVE_COUNT; ++i) {
        addWave(sum, WAVES[i], swell, WAVE_STEEPNESS / float(WAVE_COUNT), float(i) * 1.7, xz, t);
    }
    if (storm > 0.0) {
        [[dont_unroll]] for (int i = 0; i < STORM_WAVE_COUNT; ++i) {
            float share = storm * (1.0 - smoothstep(4.0, 11.0, distance / STORM_WAVES[i].z));
            addWave(sum, STORM_WAVES[i], share, STORM_STEEPNESS / float(STORM_WAVE_COUNT), float(i) * 1.7, xz, t);
        }
    }
    sum.normal = normalize(sum.normal);
    return sum;
}

#ifdef DENSITY_GLSL
const float SHORE_PERIOD = 7.5; // s between two breakers
const float SHORE_DEPTH = 11.0; // m, deeper water has the waves of the open sea only (shoreDepth in a storm)

/** Wave at the shore: surface above the still water (m), how much of it is white. */
struct ShoreWave {
    float height;
    float foam;
};

/** s by which a wave comes later over a bottom that lies 1 m higher, depth: as in shorePhase. */
float shoreDelay(float depth) { return 5.3 / sqrt(max(depth, 0.0) + 2.3); }

/** Periods by which the crests come later or earlier along the shore, so that they are not straight. xy: slope per m, z: value. */
vec3 shoreShift(vec2 xz) {
    vec4 broad = gradientNoiseSlope(vec3(xz / 55.0, 1.5), 90u), fine = gradientNoiseSlope(vec3(xz / 9.0, 2.5), 91u);
    return 0.28 * broad.xyw / vec3(55.0, 55.0, 1.0) + 0.08 * fine.xyw / vec3(9.0, 9.0, 1.0);
}

/** 0 when a crest arrives, growing to 1 until the next one. shift: shoreShift.z, depth: of the still water, < 0 on the beach. */
float shorePhase(float shift, float depth, float t) {
    // waves slow down in shallow water: the crests bend until they run along the lines of equal depth, and close up.
    // The integral of shoreDelay: the wave itself deepens the water, it does not stand still at the edge
    float arrival = depth > 0.0 ? 10.6 * (sqrt(depth + 2.3) - sqrt(2.3)) : 1.5 * depth;
    return fract((t + arrival) / SHORE_PERIOD + shift);
}

float shorePhase(vec2 xz, float depth, float t) { return shorePhase(shoreShift(xz).z, depth, t); }

/** SHORE_DEPTH for a sea of the state 0 .. 1 (WeatherCycle). */
float shoreDepth(float sea) { return SHORE_DEPTH + 9.0 * sea; }

/** How high the waves of the moment are at a place, about 0.3 .. 1.4: sets of higher and lower ones. */
float shoreSet(vec2 xz, float t) { return 0.85 + 0.75 * gradientNoise(vec3(xz / 160.0, t / 23.0), 92u); }

/** m from trough to crest before the wave breaks. */
float shoreSwell(vec2 xz, float t, float sea) { return shoreSet(xz, t) * (1.0 + 5.0 * sea); }

/**
 * Waves that rise on the shallow ground, break where they are higher than 0.8 of the depth and run up the beach. A
 * height field: steep fronts, no curling lip. share: of a period that a cell of the grid takes. A front steeper than the cells
 * would be cut into teeth, so it gets longer, and waves shorter than two cells stay flat. depth: without the noise of the ground,
 * which would crumple the crests, bottom: the real one. shift: shoreShift.z,
 * set: shoreSet.
 */
ShoreWave shoreWave(float shift, float set, float depth, float bottom, float t, float sea, float share) {
    float psi = shorePhase(shift, depth, t);
    float swell = set * (1.0 + 5.0 * sea) * (1.0 - smoothstep(2.5 + 6.0 * sea, shoreDepth(sea), depth));

    // twice the height above the still water that they reach on the beach: the high ones of a set wet sand that the next ones leave to dry
    float runUp = (0.4 + 1.4 * sea) * (0.35 + 0.8 * set);

    // 1 at the edge of the still water, where little is left of the height of the wave
    float edge = 1.0 - smoothstep(0.0, 2.5, bottom);
    float highest = 0.8 * max(bottom, 0.0) + runUp * (1.0 - 0.53 * edge);
    float breaking = smoothstep(0.6, 1.0, swell / max(highest, 0.05));
    float front = max(mix(0.40, 0.11 + 0.10 * sea, breaking), min(4.0 * share, 0.5));
    float carried = 1.0 - smoothstep(0.25, 0.6, share);

    // the crest round enough for the cells, which cut beads out of a sharper one
    float since = sqrt(psi * psi + 4.0 * share * share) - 2.0 * share;
    float profile = max(smoothstep(1.0 - front, 1.0, psi), exp(-4.5 * since));
    ShoreWave wave;
    wave.height = min(swell, highest) * (profile - 0.25) * carried;

    // instead of a wall of water that leans against the beach: a sheet that climbs it and flows back, ever thinner. It ends at reach (m above the sea)
    float climb = min(fract(psi + 0.5 * front) / 0.8, 1.0), land = max(-bottom, 0.0);
    float reach = 2.0 * runUp * climb * (1.0 - climb) * carried;
    float thick = reach * mix(1.1, 0.4, smoothstep(0.1, 0.6, climb)) + 0.005;
    float beyond = land / max(reach, 0.01);

    // farther up it lies below the sand, also where that is hollow
    float sheet = max(min(land + thick * (1.0 - beyond * beyond), 1.3 * reach - 0.3 * land), -0.25 - 0.3 * land);
    wave.height = mix(wave.height, sheet, edge);

    // the front and the crest are white, behind them the foam dissolves
    // the water that runs up the beach is clear again
    wave.foam = breaking * mix(0.30, 1.0, smoothstep(-0.05, 0.5, bottom)) * max(smoothstep(1.0 - 0.8 * front, 1.0 - 0.2 * front, psi), exp(-3.2 * psi));
    return wave;
}

ShoreWave shoreWave(vec2 xz, float depth, float bottom, float t, float sea, float share) {
    return shoreWave(shoreShift(xz).z, shoreSet(xz, t), depth, bottom, t, sea, share);
}

/** Share of the waves of the shore that is left at a river: where it reaches the sea its own surface lies on the same level. weight: of the river. */
float shoreAtRiver(float weight) { return 1.0 - smoothstep(0.2, 0.6, weight); }

float shoreAtRiver(InlandWater water) { return shoreAtRiver(water.kind == WATER_RIVER ? water.weight : 0.0); }
#endif

#endif
