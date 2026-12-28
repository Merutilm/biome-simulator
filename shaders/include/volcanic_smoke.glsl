//
// Created by Claude Opus 5.6 on 2026-12-28.
//
// Smoke over the craters with lava and steam where lava runs into the sea (src/render/VolcanicSmoke.hpp), shared by the
// pass of the clouds and their shadow map. A plume rises fast, is bent over by the wind and widens as it takes in air:
// its middle line is height = rise * downwind^(2/3). Its billows are a noise over the time since the smoke left the
// opening, so that they travel along the line with it.
// Define SMOKE_BINDING; includers: density.glsl, scene_common.glsl and wind.glsl first.

#ifndef VOLCANIC_SMOKE_GLSL
#define VOLCANIC_SMOKE_GLSL

/** SmokePlume in src/terrain/SmokePlumes.hpp. */
struct SmokePlume {
    vec4 vent;   // xyz: middle of the opening, w: its radius (m)
    vec4 nature; // x: rise, y: optical depth across the opening, z: s until it thins out, w: 0 white steam .. 1 dark ash
    vec4 glow;   // x: radius of the lava below (m), 0: none, y: random number of its own
};

const uint MAX_PLUMES = 8u; // VolcanicSmoke::MAX_PLUMES

layout (std430, set = 0, binding = SMOKE_BINDING) readonly buffer SmokePlumes {
    uvec4 smokeHeader; // x: the newest list, y: number of its plumes
    SmokePlume smokePlumes[];
};

const float SMOKE_SPEED = 11.7;   // m/s downwind, cloudWind
const float SMOKE_SPREAD = 0.30;  // m wider per m of height
const float SMOKE_EDGE = 1.3;     // the billows reach this far, in radii

/** A place in a plume. */
struct SmokePlace {
    float across;  // way from the middle line, 1: at the radius
    float radius;  // m
    float age;     // s since it left the opening
    vec2 offset;   // m from the middle line: upward, sideways
};

int smokeCount() { return int(min(smokeHeader.y, MAX_PLUMES)); }

SmokePlume smokePlume(int i) {
    SmokePlume plume = smokePlumes[smokeHeader.x * MAX_PLUMES + uint(i)];

    // a gale presses it down
    plume.nature.x *= 1.0 - 0.5 * galeShare(stormLevel(scene));
    return plume;
}

/** From the world to: x: downwind, y: up, z: across the wind, m from the opening. */
vec3 smokeSpace(vec3 p, SmokePlume plume) {
    vec3 d = p - plume.vent.xyz;
    return vec3(dot(d.xz, WIND_DIRECTION), d.y, d.z * WIND_DIRECTION.x - d.x * WIND_DIRECTION.y);
}

/** The direction dir in smokeSpace. */
vec3 smokeDirection(vec3 dir) {
    return vec3(dot(dir.xz, WIND_DIRECTION), dir.y, dir.z * WIND_DIRECTION.x - dir.x * WIND_DIRECTION.y);
}

/** m/s along the middle line at this age: x: downwind, y: up. */
vec2 smokeVelocity(float age, SmokePlume plume) {
    return vec2(SMOKE_SPEED, 0.667 * plume.nature.x * pow(SMOKE_SPEED, 0.667) * pow(max(age, 1.0), -0.333));
}

/** q: smokeSpace, t: s */
SmokePlace smokePlace(vec3 q, SmokePlume plume, float t) {
    float rise = plume.nature.x;
    float y = max(q.y, 0.0);
    float line = pow(y / rise, 1.5);

    // from the line at the same height along its normal: right near the line, and never too near far from it
    float slope = 1.5 * line / max(y, 1.0);
    float normal = inversesqrt(1.0 + slope * slope);
    float off = (q.x - line) * normal;
    float height = max(y + off * slope * normal, 0.0);
    float age = pow(height / rise, 1.5) / SMOKE_SPEED;
    float radius = plume.vent.w + SMOKE_SPREAD * height;

    // it staggers
    float then = (age - t) / 60.0 + plume.glow.y;
    float loose = 0.45 * radius * smoothstep(0.0, 3.0 * plume.vent.w, height);
    vec2 offset = vec2(-off, q.z) + loose * vec2(gradientNoise(vec3(then, 0.5, 1.5), 130u), 1.6 * gradientNoise(vec3(0.6 * then, 5.5, 2.5), 131u));
    return SmokePlace(length(offset) / radius, radius, age, offset);
}

/** Extinction (1/m) in the middle of the plume at a place. */
float smokeExtinction(SmokePlace at, SmokePlume plume, float height) {
    float thin = pow(plume.vent.w / at.radius, 0.45) * exp(-at.age / plume.nature.z);
    return plume.nature.y / (2.0 * plume.vent.w) * thin * plume.vent.w / at.radius * smoothstep(0.0, 0.6 * plume.vent.w, height);
}

/** 0 .. 1, the shape without its billows. */
float smokeShape(SmokePlace at) { return smoothstep(1.05, 0.35, at.across); }

/** Billows of one size. scale: the size of the eddies is 2^scale of those at the opening */
float smokeBillow(SmokePlace at, SmokePlume plume, float scale, float t) {
    float size = plume.vent.w * exp2(scale);

    // the speed where the plume is that wide: constant in time, or the pattern would be torn
    float height = max((size - plume.vent.w) / SMOKE_SPREAD, 0.5 * plume.vent.w);
    float speed = length(smokeVelocity(pow(height / plume.nature.x, 1.5) / SMOKE_SPEED, plume));
    vec3 q = vec3(at.offset, (at.age - t) * speed) / (0.85 * size) + vec3(0.0, 0.0, plume.glow.y);

    // round heads with sharp folds between them
    float big = abs(gradientNoise(q, 132u));
    float middle = abs(gradientNoise(2.3 * q + 0.7 * big, 133u));
    float small = abs(gradientNoise(5.1 * q + 0.9 * middle, 134u));
    return 1.1 * big + 0.6 * middle + 0.32 * small;
}

/** 0 .. 1. head: 0 in the folds between the billows .. 1 on their heads */
float smokeDensity(SmokePlace at, SmokePlume plume, float t, out float head) {
    head = 0.0;
    if (at.across >= SMOKE_EDGE) return 0.0;

    // the eddies grow with the plume: from one size to the next
    float scale = log2(at.radius / plume.vent.w);
    float whole = floor(scale), part = smoothstep(0.25, 0.75, scale - whole);
    float billow = 0.0;
    if (part < 1.0) billow += (1.0 - part) * smokeBillow(at, plume, whole, t);
    if (part > 0.0) billow += part * smokeBillow(at, plume, whole + 1.0, t);

    head = smoothstep(0.10, 0.62, billow);

    // old smoke is torn to wisps
    float torn = smoothstep(0.4, 2.2, at.age / plume.nature.z);
    float dense = 0.62 - at.across * at.across * (0.95 + 0.4 * torn) + (1.25 + 0.3 * torn) * (billow - 0.34);
    return smoothstep(0.0, mix(0.22, 0.75, torn), dense);
}

/** Part of the ray q + dir * t (smokeSpace) that may meet the plume, y <= x: none. */
vec2 smokeSpan(vec3 q, vec3 dir, SmokePlume plume) {
    float far = min(3.2 * plume.nature.z * SMOKE_SPEED, 14000.0);
    float height = plume.nature.x * pow(far, 0.667);
    float wide = 1.45 * (plume.vent.w + SMOKE_SPREAD * height);
    vec3 low = vec3(-2.0 * plume.vent.w - 0.12 * height, 0.0, -wide), high = vec3(far, height + wide, wide);
    vec3 inverse = 1.0 / mix(dir, vec3(1e-5), lessThan(abs(dir), vec3(1e-5)));
    vec3 a = (low - q) * inverse, b = (high - q) * inverse;
    vec3 first = min(a, b), last = max(a, b);
    return vec2(max(max(first.x, first.y), max(first.z, 0.0)), min(last.x, min(last.y, last.z)));
}

/** Share of the light of the sun that comes through all the plumes on the way from p, without their billows. */
float smokeTransmittance(vec3 p, vec3 sunDir, float t) {
    const int STEPS = 14;
    float tau = 0.0;
    int count = smokeCount();
    for (int i = 0; i < count; ++i) {
        SmokePlume plume = smokePlume(i);
        vec3 q = smokeSpace(p, plume), dir = smokeDirection(sunDir);
        vec2 span = smokeSpan(q, dir, plume);
        float step = (span.y - span.x) / float(STEPS);
        [[dont_unroll]] for (int j = 0; j < STEPS && step > 0.0; ++j) {
            vec3 at = q + dir * (span.x + (float(j) + 0.5) * step);
            SmokePlace place = smokePlace(at, plume, t);

            // a step longer than the plume is wide counts its share only
            float inside = clamp((1.2 - place.across) * place.radius / step + 0.5, 0.0, 1.0);
            tau += inside * smokeShape(place) * smokeExtinction(place, plume, at.y) * min(step, 2.0 * place.radius);
        }
    }
    return exp(-0.6 * tau);
}

#endif
