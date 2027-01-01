#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.6 on 2026-12-27.
//
// Falling sheet: strands that keep their shape while they fall, clear at the lip, white and torn at the foot.
// Puffs: soft spots of mist and clouds of white drops, already lit and in the fog.

#include "terrain_common.glsl"
#include "scene_common.glsl"
#include "density.glsl"

layout (push_constant) uniform Push { ScenePush scene; };

layout (location = 0) in vec3 inRelPos;
layout (location = 1) in vec4 inSheet;
layout (location = 2) in vec3 inLight;
layout (location = 3) flat in float inKind;
layout (location = 4) in vec2 inCorner;
layout (location = 5) in float inIce;
layout (location = 6) flat in vec2 inInto;
layout (location = 7) flat in float inMud;
layout (location = 0) out vec4 outColor;

void main() {
    float t = scene.cameraFrac.w;
    if (inKind > 0.5) {
        float r2 = dot(inCorner, inCorner);
        if (r2 > 1.0) discard;
        if (inKind > 2.5) {
            // a ragged lump
            float torn = gradientNoise(vec3(inCorner * 1.9 + inSheet.xy, 1.5), 111u);
            outColor = vec4(inLight * (1.0 + 0.25 * inCorner.y), inSheet.w * smoothstep(0.05, 0.25, 0.75 - r2 + 0.7 * torn));
            return;
        }
        if (inKind > 1.5) {
            // single drops: spots of a noise, denser in the middle
            vec2 at = inCorner * 6.5 + inSheet.xy;
            float spots = gradientNoise(vec3(at, t * 1.5), 111u) + 0.9 * gradientNoise(vec3(at * 2.6, t * 2.0), 112u);
            outColor = vec4(inLight, inSheet.w * smoothstep(0.0, 0.45, spots + 0.45 - 0.9 * r2) * (1.0 - r2));
            return;
        }

        // billows that eat into the round spot, each puff turned another way
        float turn = inSheet.x + 0.05 * t * sin(inSheet.y);
        vec2 at = mat2(cos(turn), sin(turn), -sin(turn), cos(turn)) * inCorner + inSheet.xy;
        float big = gradientNoise(vec3(at * 1.3, t * 0.22), 94u);
        float small = gradientNoise(vec3(at * 3.1 + 0.6 * big, t * 0.45), 123u);
        float wisps = gradientNoise(vec3(at * 7.3 + 0.8 * small, t * 0.8), 124u);
        float body = 1.0 - r2;
        float dense = smoothstep(0.0, 0.9, 1.1 * body - 0.3 + 1.1 * big + 0.6 * small + 0.3 * wisps) * smoothstep(0.0, 0.5, body);
        dense *= smoothstep(-0.2, 2.2, inRelPos.y - inSheet.z);
        outColor = vec4(inLight * (1.0 + 0.35 * small + 0.2 * wisps), inSheet.w * dense);
        return;
    }

    // a drop left the lip at the time t - inSheet.y: the pattern falls with the water, faster and faster
    float left = inSheet.y - t;
    float across = inSheet.x;
    float w = inSheet.z;
    float broad = gradientNoise(vec3(across * 0.45, left * 0.9, 3.5), 95u);
    float strands = gradientNoise(vec3(across * 1.9 + broad, left * 2.2, 4.5), 96u);
    float fine = gradientNoise(vec3(across * 6.0, left * 5.0, 5.5), 97u);
    float flow = inCorner.x;

    // clots of white water that stay behind the rest and break up
    float clots = gradientNoise(vec3(across * 0.8 + 0.6 * strands, left * 3.6, 6.5), 102u);
    float white = 0.22 + 0.5 * w + 0.45 * strands + 0.25 * fine + 0.5 * broad + 0.7 * clots;
    white = smoothstep(0.0, 0.9, white);

    // the bed lies below the lip: closed there, torn into streams on the way down
    float torn = strands + 0.5 * fine + 0.8 * clots;
    float solid = smoothstep(-0.25, 0.35, mix(1.0, flow, smoothstep(0.0, 0.2, w)) - 0.35 + 0.55 * torn * (0.4 + w) * smoothstep(0.0, 0.1, w)) * (0.95 - 0.35 * w * smoothstep(0.2, -0.4, torn));

    // in a flood it carries soil along, its foam, too
    vec3 body = mix(vec3(0.10, 0.22, 0.24), 3.2 * MUDDY_WATER, inMud) * inLight;

    // above the lip it is still the river (water.frag): dark, and the sky in it
    float calm = smoothstep(1.5, 9.0, inCorner.y);
    if (calm > 0.0) {
        vec2 xz = inRelPos.xz + cameraWorld(scene).xz + 2.0 * t * inInto;
        vec2 slope = 0.05 * gradientNoiseSlope(vec3(xz * 0.06, t * 0.15), 78u).xy + 0.016 * gradientNoiseSlope(vec3(xz * 0.35, t * 0.6), 77u).xy;
        vec3 n = normalize(vec3(-slope.x, 1.0, -slope.y)), v = normalize(-inRelPos);
        vec3 r = reflect(-v, n);
        r.y = abs(r.y) + 1e-3;
        float fresnel = 0.02 + 0.98 * pow(1.0 - max(dot(n, v), 0.0), 5.0);
        vec3 river = mix(mix(vec3(0.035, 0.06, 0.055), MUDDY_WATER, inMud) * skyLevel(SKY_LIGHT), skyColor(normalize(r), SKY_LIGHT) * deckShade(SKY_LIGHT), fresnel);
        body = mix(body, river, calm);
        white *= 1.0 - calm;
    }
    vec3 color = mix(body, mix(vec3(0.86, 0.90, 0.93), vec3(0.64, 0.56, 0.43), 0.8 * inMud) * inLight, white);
    if (inIce > 0.0) {
        // m below the lip, from the time the water would have needed
        float below = 4.905 * inSheet.y * inSheet.y;
        float columns = gradientNoise(vec3(across * 0.9, below * 0.06, 7.5), 120u);
        float icicles = gradientNoise(vec3(across * 3.4 + 1.5 * columns, below * 0.16, 8.5), 121u);
        float grain = gradientNoise(vec3(across * 2.0, below * 1.1, 9.5), 122u);

        // white with air bubbles and rime, blue where it is thick and clear; dark between the columns
        vec3 albedo = mix(vec3(0.34, 0.56, 0.68), vec3(0.84, 0.90, 0.94), smoothstep(-0.35, 0.45, 0.7 * columns + 0.5 * grain + 0.35 * icicles));
        float shade = 0.55 + 0.45 * smoothstep(-0.5, 0.3, columns + 0.9 * icicles);
        color = mix(color, albedo * shade * inLight, inIce);

        // above the lip the ice of the river
        color = mix(color, vec3(0.70, 0.78, 0.84) * inLight, calm * inIce);
        solid = mix(solid, smoothstep(-0.62, -0.42, icicles + 0.6 * columns - 0.25 * inSheet.z), inIce * (1.0 - calm));
    }
    outColor = vec4(sceneFog(color, inRelPos, scene), solid * inSheet.w);
}
