#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// The threads of a web are thinner than a pixel from half a metre on: each pixel gets the share of it that they cover, and where
// even the gaps between them are too small to be seen the mean of them.

#include "scene_common.glsl"
#include "wind.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
#define HEADLAMP_BEAM_ONLY
#include "headlamp.glsl"

layout (location = 0) in vec3 inRelPos;
layout (location = 1) in vec2 inCorner;
layout (location = 2) in vec2 inReach;
layout (location = 3) in vec3 inLamp;
layout (location = 4) flat in vec3 inAcross;
layout (location = 5) flat in vec3 inUp;
layout (location = 6) flat in vec4 inKind;
layout (location = 0) out vec4 outColor;

const float TWO_PI = 6.2831853;

/** 0 .. 1 of a number and the dice of the web. */
float lot(float n, float dice) { return windHash(floatBitsToInt(vec2(n * 0.731 + 3.7, dice * 91.7 + 1.3))); }

/** Scattering of droplets and threads, most of it forward; 1 on average over all directions. */
float forward(float mu, float g) { return (1.0 - g * g) / pow(1.0 + g * g - 2.0 * g * mu, 1.5); }

void breath() {
    float r2 = dot(inCorner, inCorner);
    if (r2 >= 1.0) discard;

    // it curls while it spreads
    vec2 at = inCorner * 1.3 + 13.0 * inKind.w;
    float t = scene.cameraFrac.w;
    float big = windNoise(at * 1.1 + vec2(0.0, 0.5 * t)), small = windNoise(at * 2.7 + 1.8 * big - vec2(0.3 * t, 0.0));
    float dense = (1.0 - r2) * smoothstep(0.15, 0.95, 0.62 * big + 0.38 * small + 0.55 * (1.0 - r2) - 0.12);

    vec3 v = normalize(inRelPos), l = KEY_DIR;
    float toLamp = forward(-0.9, 0.35);

    // the droplets are white, and the snow, the trees and the clouds around them are not blue: a pale grey in the shade
    vec3 sky = mix(SKY_AMBIENT, vec3(dot(SKY_AMBIENT, vec3(0.2126, 0.7152, 0.0722))), 0.93);
    vec3 light = KEY_COLOR * 0.22 * inReach.x * forward(dot(v, l), 0.35) + sky * 2.0 * mix(0.06, 1.0, inReach.y) + inLamp * 0.45 * toLamp;
    outColor = vec4(sceneFog(light, inRelPos, scene), inKind.z * dense);
}

/** Share of a pixel that a thread covers: d: m to its middle, width: m, pixel: m */
float covered(float d, float width, float pixel) { return min(width / pixel, 1.0) * clamp(1.0 - d / max(pixel, width), 0.0, 1.0); }

void main() {
    if (inKind.x < 0.5) {
        breath();
        return;
    }
    vec2 p = inCorner;
    float size = inKind.y, dice = inKind.w, dew = inKind.x - 1.0;
    float pixel = max(length(fwidth(p)) * 0.7071 * size, 1e-5);

    // the frame: five or six threads between the points where it is fastened, the web in it hangs a little
    p.y += 0.05;
    float r = length(p), angle = atan(p.y, p.x) / TWO_PI + 0.5;
    const int HOLDS = 5;
    float inside = 1e3, hold = 1e3;
    vec2 frameWay = vec2(1.0, 0.0), holdWay = vec2(1.0, 0.0);
    [[unroll]] for (int k = 0; k < HOLDS; ++k) {
        float a = (float(k) + 0.62 * (lot(float(k), dice) - 0.5)) / float(HOLDS) * TWO_PI;
        float b = (float(k + 1) + 0.62 * (lot(float((k + 1) % HOLDS), dice) - 0.5)) / float(HOLDS) * TWO_PI;
        vec2 A = vec2(cos(a), sin(a)) * (1.12 + 0.16 * lot(float(k) + 9.0, dice)), B = vec2(cos(b), sin(b)) * (1.12 + 0.16 * lot(float((k + 1) % HOLDS) + 9.0, dice));
        vec2 along = normalize(B - A);
        float off = dot(p - A, vec2(-along.y, along.x));
        if (off < inside) {
            inside = off;
            frameWay = along;
        }

        // from the corner on outward
        vec2 out2 = normalize(A);
        float beside = dot(p, out2) > length(A) ? abs(dot(p, vec2(-out2.y, out2.x))) : length(p - A);
        if (beside < hold) {
            hold = beside;
            holdWay = out2;
        }
    }
    float width = mix(0.00022, 0.00075, dew);
    float cover = covered(abs(inside) * size, 1.6 * width, pixel) * step(0.0, 1.35 - r);
    vec2 way = frameWay;

    // these end in the leaves, upward earlier: the crown of a shrub is narrow there
    float reach = mix(1.6, 1.36, smoothstep(0.2, 0.8, holdWay.y));
    float held = covered(hold * size, 1.6 * width, pixel) * step(inside, 0.0) * (1.0 - smoothstep(reach - 0.2, reach, r));
    if (held > cover) way = holdWay;
    cover = max(cover, held);
    if (inside > 0.0) {
        // the radii, unevenly spread
        float count = 23.0 + floor(8.0 * lot(21.0, dice)), place = angle * count, nearest = floor(place);
        float beside = 1.0, before = 0.0, after = 1.0;
        [[unroll]] for (int k = -1; k <= 1; ++k) {
            float id = nearest + float(k), at = id + 0.5 + 0.55 * (lot(mod(id, count) + 40.0, dice) - 0.5);
            beside = min(beside, abs(place - at));
            if (at <= place) before = at;
        }
        [[unroll]] for (int k = 1; k >= -1; --k) {
            float id = nearest + float(k), at = id + 0.5 + 0.55 * (lot(mod(id, count) + 40.0, dice) - 0.5);
            if (at > place) after = at;
        }
        vec2 outward = p / max(r, 1e-3);
        float spokes = r > 0.05 ? covered(beside / count * TWO_PI * r * size, width, pixel) : 0.0;

        // the sticky thread: straight from one of them to the next, drawn inward by its weight; nothing around the hub but a few turns
        float across = clamp((place - before) / max(after - before, 1e-3), 0.0, 1.0);
        float half2 = 0.5 * (after - before) / count * TWO_PI;
        float rho = r * cos((across - 0.5) * 2.0 * half2) / cos(half2) + 0.10 * r * half2 * 4.0 * across * (1.0 - across) * 0.5;
        float gap = mix(0.0034, 0.0056, clamp(rho, 0.0, 1.0)) * mix(0.85, 1.25, lot(22.0, dice)) / size;
        float turns = rho / gap + angle, ring = floor(turns);

        // some of its pieces are missing
        float piece = lot(ring * 7.0 + floor(place + 0.5) * 0.37, dice);
        float turnsNear = abs(fract(turns) - 0.5) * gap * size;
        float spiral = step(0.24 + 0.05 * lot(23.0, dice), rho) * step(rho, 0.93) + step(0.05, rho) * step(rho, 0.11);

        // the drops hang on it like beads
        float beads = mix(1.0, 0.35 + 1.3 * smoothstep(0.35, 0.75, 0.5 + 0.5 * sin(rho * angle * TWO_PI * size / 0.0035 * TWO_PI)), dew * (1.0 - smoothstep(0.0006, 0.0014, pixel)));
        float seen = smoothstep(2.2, 3.4, gap * size / pixel);
        float fine = covered(turnsNear, width, pixel) * beads * step(0.05, piece);
        float mean = 0.95 * min(width / (gap * size), 1.0);
        float sticky = spiral * mix(mean, fine, seen);
        if (sticky > max(cover, spokes)) {
            way = vec2(-outward.y, outward.x);
        } else if (spokes > cover) {
            way = outward;
        }
        cover = max(max(cover, spokes), sticky);
    }
    cover *= inKind.z;
    if (cover < 0.002) discard;

    // a thread mirrors the light in a cone around itself: parts of the web flash up while one walks past
    vec3 v = -normalize(inRelPos), l = KEY_DIR, thread = way.x * inAcross + way.y * inUp;
    vec3 lampWay = normalize(headlampPosition() - inRelPos);
    vec2 cone = vec2(dot(thread, v) + dot(thread, l), dot(thread, v) + dot(thread, lampWay));
    vec2 gleam = exp(-cone * cone / 0.02);
    vec3 light = KEY_COLOR * inReach.x * (0.10 + 0.55 * gleam.x + 0.05 * forward(-dot(v, l), 0.75) * (1.0 + dew)) + SKY_AMBIENT * mix(0.05, 1.0, inReach.y) * (0.8 + 0.8 * dew);
    light += inLamp * (0.10 + 0.45 * gleam.y);
    outColor = vec4(light, min(cover, 0.6));
}
