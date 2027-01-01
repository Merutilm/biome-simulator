//
// Created by Claude Opus 5.6 on 2026-12-28.
//
// Patterns that a river carries along: noise in two layers that drift with the water and take turns, so that the bends
// do not tear them. flow: m/s (flowAt). Needs density.glsl.

#ifndef RIVER_FLOW_GLSL
#define RIVER_FLOW_GLSL

struct FlowPhase {
    // m a layer has drifted, and its share
    vec2 drift[2];
    vec2 share;
};

/** Where the two layers are at the time t; the noise keeps the river from pulsing as a whole. */
FlowPhase flowPhase(vec2 xz, vec2 flow, float t) {
    const float PERIOD = 2.4;
    float turn = t / PERIOD + 0.8 * gradientNoise(vec3(xz / 26.0, 2.5), 115u);
    FlowPhase phase;
    for (int i = 0; i < 2; ++i) {
        float at = fract(turn + 0.5 * float(i));
        phase.drift[i] = flow * PERIOD * (at - 0.5) + 41.0 * float(i);
        phase.share[i] = 1.0 - abs(2.0 * at - 1.0);
    }

    // as strong in the middle between two turns as at them
    phase.share /= length(phase.share);
    return phase;
}

/** Drifting noise of 1 / scale metres. xy: slope for the noise's own coordinates, z: value. */
vec3 flowNoise(vec2 xz, float scale, float t, FlowPhase phase, uint seed) {
    vec3 sum = vec3(0.0);
    [[dont_unroll]] for (int i = 0; i < 2; ++i) {
        sum += phase.share[i] * gradientNoiseSlope(vec3((xz - phase.drift[i]) * scale, t), seed).xyw;
    }
    return sum;
}

/** Only the value of flowNoise. */
float flowValue(vec2 xz, float scale, float t, FlowPhase phase, uint seed) {
    float sum = 0.0;
    [[dont_unroll]] for (int i = 0; i < 2; ++i) sum += phase.share[i] * gradientNoise(vec3((xz - phase.drift[i]) * scale, t), seed);
    return sum;
}

/** The value of drifting noise, drawn out along the river. */
float flowStreaks(vec2 xz, vec2 flow, float scale, float t, FlowPhase phase, uint seed) {
    vec2 along = flow * (0.35 / (scale * max(length(flow), 0.1)));
    float sum = 0.0;
    [[dont_unroll]] for (int i = 0; i < 4; ++i) {
        vec2 from = phase.drift[i & 1] + along * float(i - 1 - (i & 1));
        sum += phase.share[i & 1] * gradientNoise(vec3((xz - from) * scale, t), seed);
    }
    return 0.65 * sum;
}

/** Flow (flowAt) of a river in a flood, floodAt: swifter in its bed, slow where it stands on the land. weight: of InlandWater */
vec2 floodedFlow(vec2 flow, vec4 flood, float weight) {
    float muddy = min(4.0 * flood.w, 1.0);
    return flow * ((1.0 + 0.7 * flood.w) * mix(1.0, mix(0.3, 1.0, smoothstep(0.0, 0.5, weight)), muddy));
}

/** 0 .. 1, how much a river is a rapid. */
float rapidShare(float speed) { return smoothstep(1.7, 3.4, speed); }

/** The waves that stand over the stones of a rapid. xy: slope, z: height (m). */
vec3 rapidWave(vec2 xz, float t, float rapid) {
    const float SCALE = 0.5, HEIGHT = 0.42;
    return HEIGHT * rapid * vec3(SCALE, SCALE, 1.0) * gradientNoiseSlope(vec3(xz * SCALE, t * 0.8), 116u).xyw;
}

#endif
