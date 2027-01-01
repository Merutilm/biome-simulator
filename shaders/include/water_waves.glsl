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
// Breakers.hpp: the clock of the breakers begins again after so many of them, the share of its period in which one runs up the beach
// and when it has flown back
const float SHORE_WAVES = 1024.0;
const float SHORE_UP = 0.34;
const float SHORE_BACK = 0.96;
const float SHORE_DEPTH = 11.0; // m, deeper water has the waves of the open sea only (shoreDepth in a storm)

/** Wave at the shore: surface above the still water (m), how much of it is white. */
struct ShoreWave {
    float height;
    float foam;
};

/** s between two breakers: shore_period in Breakers.hpp. sea: state of the sea, 0 .. 1 (WeatherCycle) */
float shorePeriod(float sea) { return 7.5 + 5.5 * sea; }

/** m that the breakers add to the depth of the water under them: the higher they are, the faster they run, shore_lift. */
float shoreLift(float sea) { return 2.3 + 6.6 * sea; }

/** s by which a wave comes later over a bottom that lies 1 m higher, depth: as in shoreWaves. */
float shoreDelay(float depth, float sea) { return 5.32 / sqrt(max(depth, 0.0) + shoreLift(sea)); }

/** Periods by which the crests come later or earlier along the shore, so that they are not straight. xy: slope per m, z: value. */
vec3 shoreShift(vec2 xz) {
    vec4 broad = gradientNoiseSlope(vec3(xz / 55.0, 1.5), 90u), fine = gradientNoiseSlope(vec3(xz / 9.0, 2.5), 91u);
    return 0.28 * broad.xyw / vec3(55.0, 55.0, 1.0) + 0.08 * fine.xyw / vec3(9.0, 9.0, 1.0);
}

/**
 * Breakers that have come to a place, a whole number when a crest arrives: shore_waves. shift: shoreShift.z, depth: of the still
 * water, < 0 on the beach, clock: of the breakers (seaClock). Not time / period: a period that grows with the sea would make the
 * phase of all the time since the start race.
 */
float shoreWaves(float shift, float depth, float clock, float sea) {
    // waves slow down in shallow water: the crests bend until they run along the lines of equal depth, and close up.
    // The integral of shoreDelay: the wave itself deepens the water, it does not stand still at the edge
    float lift = shoreLift(sea);
    float arrival = depth > 0.0 ? 10.64 * (sqrt(depth + lift) - sqrt(lift)) : 0.43 * shoreDelay(0.0, sea) * depth;
    return clock + arrival / shorePeriod(sea) + shift;
}

/** 0 when a crest arrives, growing to 1 until the next one. */
float shorePhase(vec2 xz, float depth, float clock, float sea) { return fract(shoreWaves(shoreShift(xz).z, depth, clock, sea)); }

/** SHORE_DEPTH for a sea of the state 0 .. 1 (WeatherCycle). */
float shoreDepth(float sea) { return SHORE_DEPTH + 9.0 * sea; }

/** How high the waves of the moment are at a place, about 0.3 .. 1.4: sets of higher and lower ones. */
float shoreSet(vec2 xz, float t) { return 0.85 + 0.75 * gradientNoise(vec3(xz / 160.0, t / 23.0), 92u); }

/** m from trough to crest before the wave breaks. */
float shoreSwell(vec2 xz, float t, float sea) { return shoreSet(xz, t) * (1.0 + 5.0 * sea); }

/** Share of its period that the front of a breaker takes: shore_front. */
float shoreFront(float sea) { return 0.11 + 0.04 * sea; }

// m of water, where it is deeper nothing is left of the sheets
const float SHEET_ENDS = 2.5;

/** The water that a breaker sends up the beach: ShoreSheet in Breakers.hpp. */
struct ShoreSheet {
    // m above the sea, where its edge is now and where it turns
    float line;
    float top;

    // 0 .. 1, running up .. flowing back, and how much of the way back is done
    float back;
    float gone;
};

/** waves: shoreWaves, set: shoreSet, depth: as shoreWaves. No two are alike, neither one after the other nor along the beach. */
ShoreSheet shoreSheet(vec2 xz, float waves, float set, float depth, float sea) {
    float running = waves + 0.5 * shoreFront(sea), number = mod(floor(running), SHORE_WAVES), s = fract(running);
    float dice = gradientNoise(vec3(xz / 34.0, 0.618 * number), 93u), lobes = gradientNoise(vec3(xz / 4.5, 0.618 * number), 94u);
    ShoreSheet sheet;
    sheet.top = shoreReach(sea) * clamp(0.08 + 0.62 * set + 0.55 * dice, 0.25, 1.0) * (1.0 + 0.22 * lobes);

    // on a bank off the shore the water runs off to all sides
    sheet.top *= 1.0 - 0.7 * smoothstep(1.5, 4.0, depth);

    // it loses its speed on the way up and flows back slower than it came
    float before = 1.0 - min(s / SHORE_UP, 1.0);
    sheet.gone = clamp((s - SHORE_UP) / (SHORE_BACK - SHORE_UP), 0.0, 1.0);
    sheet.line = sheet.top * (1.0 - before * before) * (1.0 - pow(sheet.gone, 1.6));
    sheet.back = smoothstep(0.2, 0.6, s);
    return sheet;
}

/** m of water over ground that a wave reaches when it climbs so high (shoreClimb), <= 0: dry. Blunt in front, a film on the way back. */
float shoreSheetDepth(ShoreSheet sheet, float climb) {
    float over = sheet.line - climb;
    if (over <= 0.0) return over;
    return mix(0.2, 0.05, sheet.back) * over + mix(0.05 + 0.05 * sheet.top, 0.012, sheet.back) * (1.0 - exp(-over / 0.06));
}

/**
 * x: how white the sheet is, y: the foam that it has left on ground that is dry again, in a line where it turned and in patches below.
 * gathers: 0 .. 1, how much foam comes together at this part of the edge: small waves push it along in thick and thin pieces
 */
vec2 shoreSheetFoam(ShoreSheet sheet, float climb, float gathers, float sea) {
    float over = sheet.line - climb, left = 1.0 - sheet.gone;
    float wide = mix(mix(0.3, 2.3, gathers), 1.0, sea), dense = mix(mix(0.5, 1.0, gathers), 1.0, sea);
    float edge = dense * exp(-max(over, 0.0) / (wide * (0.03 + 0.05 * sheet.top))) * mix(1.0, 0.45, sheet.back);
    float churned = mix(mix(0.25, 0.62, sea) * (1.0 - 0.3 * sheet.back), 0.1, sheet.gone);

    // from above the line: lobes of the next place do not cut it off
    float turned = (climb - 0.96 * sheet.top) / (0.03 + 0.04 * sheet.top);
    float stays = climb < sheet.top ? sheet.back * left * sqrt(left) * (mix(0.25, 0.42, sea) + 0.5 * exp(-turned * turned)) : 0.0;
    return over > 0.0 ? vec2(max(edge, churned), 0.0) : vec2(0.0, stays);
}

/**
 * Waves that rise on the shallow ground, break where they are higher than 0.8 of the depth and run up the beach. A
 * height field: steep fronts, no curling lip. share: of a period that a cell of the grid takes. A front steeper than the cells
 * would be cut into teeth, so it gets longer, and waves shorter than two cells stay flat. waves: shoreWaves at depth, which is without the
 * noise of the ground, which would crumple the crests, bottom: the real one. set: shoreSet, sheet: shoreSheet, climb: shoreClimb on the beach.
 */
ShoreWave shoreWave(float waves, float set, ShoreSheet sheet, float depth, float bottom, float climb, float sea, float share) {
    float psi = fract(waves);
    float swell = set * (1.0 + 5.0 * sea) * (1.0 - smoothstep(2.5 + 6.0 * sea, shoreDepth(sea), depth));

    // 1 at the edge of the still water, where little is left of the height of the wave
    float edge = 1.0 - smoothstep(0.0, SHEET_ENDS, bottom);
    float highest = 0.8 * max(bottom, 0.0) + (0.4 + 1.4 * sea) * (0.35 + 0.8 * set) * (1.0 - 0.53 * edge);
    float breaking = smoothstep(0.6, 1.0, swell / max(highest, 0.05));
    float front = max(mix(0.40, shoreFront(sea), breaking), min(4.0 * share, 0.5));
    float carried = 1.0 - smoothstep(0.25, 0.6, share);

    // the crest round enough for the cells, which cut beads out of a sharper one
    float since = sqrt(psi * psi + 4.0 * share * share) - 2.0 * share;
    float profile = max(smoothstep(1.0 - front, 1.0, psi), exp(-4.5 * since));
    ShoreWave wave;
    wave.height = min(swell, highest) * (profile - 0.25) * carried;

    // instead of a wall of water that leans against the beach: a sheet that climbs it and flows back, ever thinner.
    // Not on a bank under water, and lower where the cells are too coarse for its front
    float over = shoreSheetDepth(sheet, climb) * mix(0.4, 1.0, carried);
    wave.height = mix(wave.height, max(-bottom, 0.0) + over, edge * (1.0 - smoothstep(1.0, 3.0, depth) * smoothstep(0.0, 0.6, bottom)));

    // the front and the crest are white, behind them the foam dissolves
    // the water that runs up the beach is clear again
    wave.foam = breaking * mix(0.30, 1.0, smoothstep(-0.05, 0.5, bottom)) * max(smoothstep(1.0 - 0.8 * front, 1.0 - 0.2 * front, psi), exp(-3.2 * psi));
    return wave;
}

/** Share of the waves of the shore that is left at a river: where it reaches the sea its own surface lies on the same level. weight: of the river. */
float shoreAtRiver(float weight) { return 1.0 - smoothstep(0.2, 0.6, weight); }

/** flooded: 0 .. 1, whether the river covers the place now, floodAt(xz).z */
float shoreAtRiver(InlandWater water, float flooded) { return shoreAtRiver(water.kind == WATER_RIVER ? max(water.weight, flooded) : 0.0); }
#endif

#endif
