//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Grass that lies where somebody walked. TroddenMap (src/vegetation/TroddenMap.hpp) is the same on the CPU. The includer that
// looks the map up defines TRODDEN_BINDING before; needs wind.glsl (FLOW_STEP).

#ifndef TRODDEN_GLSL
#define TRODDEN_GLSL

// m, how far away grass is seen to lie: whole up to the first, not at all from the second on
const vec2 TRODDEN_REACH = vec2(32.0, 40.0);

/** trodden_share: how far a blade lies age s after a foot pressed it from before down to depth. */
float troddenShare(float before, float depth, float duration, float age, float dice) {
    const float DOWN = 0.15;
    if (age < DOWN) return mix(before, depth, smoothstep(0.0, DOWN, age));
    float stands = duration * (0.65 + 0.7 * dice);
    return depth * (0.30 * exp(-(age - DOWN) / 9.0) + 0.70 * (1.0 - smoothstep(0.2 * stands, stands, age)));
}

/** How willingly the plants of a variant (grassVariant) lie down and stay down. */
float pliancy(uint variant) {
    switch (variant) {
        case 4u:
        case 5u: return 0.9;
        case 6u: return 0.8;
        case 7u: return 0.75;
        case 11u:
        case 15u: return 0.0;
        case 12u: return 0.5;
        case 13u: return 0.35;
        default: return 1.0;
    }
}

struct Trodden {
    // 0 .. 1, how far the grass lies, and FLOW_STEP ago
    float share;
    float before;

    // along x and z
    vec2 way;

    // 0 .. 1, whether drops and rime have been knocked off: that lasts longer
    float knocked;
};

#ifdef TRODDEN_BINDING
// Press
layout (std430, set = 0, binding = TRODDEN_BINDING) readonly buffer TroddenGrass { uvec2 presses[]; };

// TroddenMap
const int TRODDEN_SIDE = 512;

// per m
const float TRODDEN_TEXELS = 4.0;
const float TRODDEN_FORGOTTEN = 1800.0;

vec2 wayOf(float turn) { return vec2(sin(turn * 6.2831853), cos(turn * 6.2831853)); }

/** The grass at local (m in the chunk). dice: 0 .. 1, of the tuft; time: scene time (s) */
Trodden troddenAt(ivec2 chunk, vec2 local, float time, float dice) {
    vec2 q = local * TRODDEN_TEXELS - 0.5, f = fract(q);
    ivec2 corner = chunk * int(64.0 * TRODDEN_TEXELS) + ivec2(floor(q));
    float now = time * 50.0;
    uint stamp = uint(int(floor(now)));
    Trodden sum = Trodden(0.0, 0.0, vec2(0.0), 0.0);
    [[dont_unroll]] for (int i = 0; i < 4; ++i) {
        ivec2 texel = corner + ivec2(i & 1, i >> 1);
        ivec2 wrapped = texel & (TRODDEN_SIDE - 1);
        uvec2 press = presses[wrapped.y * TRODDEN_SIDE + wrapped.x];
        uint tile = (uint(texel.x >> 9) & 63u) | (uint(texel.y >> 9) & 63u) << 6;
        if (press.y != 0u && press.x >> 20 == tile) {
            float age = (float((stamp - press.x) & 0xFFFFFu) + fract(now)) / 50.0;
            float weight = ((i & 1) != 0 ? f.x : 1.0 - f.x) * ((i >> 1) != 0 ? f.y : 1.0 - f.y);
            float depth = float((press.y >> 8) & 63u) / 63.0, before = float((press.y >> 20) & 63u) / 63.0;
            float duration = 60.0 + 10.0 * float(press.y >> 26);
            float share = weight * troddenShare(before, depth, duration, age, dice);
            sum.share += share;
            sum.before += weight * troddenShare(before, depth, duration, max(age - FLOW_STEP, 0.0), dice);
            vec2 way = wayOf((float(press.y & 255u) + 0.5) / 256.0);
            if (age < 0.15) way = mix(before * wayOf((float((press.y >> 14) & 63u) + 0.5) / 64.0), depth * way, smoothstep(0.0, 0.15, age));
            sum.way += (share + 1e-4) * way;
            sum.knocked += weight * depth * (1.0 - smoothstep(0.5 * TRODDEN_FORGOTTEN, TRODDEN_FORGOTTEN, age));
        }
    }
    return sum;
}
#endif

/**
 * A point p of a tuft (m from its root, y up) after it has been laid down by share a toward way. tip: end of the blade it belongs to,
 * up: 0 root .. 1 end, dice: 0 .. 1, of the blade; rise: slope of the ground
 */
vec3 layDown(vec3 p, vec3 tip, float up, float height, vec2 way, float a, float dice, vec2 rise) {
    // blades that lean away from the way have farther to go; few lie quite flat
    float leans = atan(dot(tip.xz, way), max(tip.y, 1e-3));
    float angle = a * max(mix(1.25, 1.54, dice) - leans, 0.0) * smoothstep(0.0, 0.30, up);
    float along = dot(p.xz, way), c = cos(angle), s = sin(angle);
    float forward = along * c + p.y * s;

    // and combed: what stood out to the sides is drawn along
    vec2 spread = way * forward + (p.xz - way * along) * (1.0 - 0.6 * a * up);
    vec3 q = vec3(spread.x, max(p.y * c - along * s, 0.06 * up * height * a), spread.y);

    // along the slope, not into it
    q.y += a * dot(rise, q.xz);
    return q;
}

#endif
