#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.6 on 2026-12-27.
// Modified by Claude Opus 5.6 on 2026-12-28.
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
layout (location = 0) out vec4 outColor;

void main() {
    float t = scene.cameraFrac.w;
    if (inKind > 0.5) {
        float r2 = dot(inCorner, inCorner);
        if (r2 > 1.0) discard;
        if (inKind > 1.5) {
            // single drops: spots of a noise, denser in the middle
            vec2 at = inCorner * 6.5 + inSheet.xy;
            float spots = gradientNoise(vec3(at, t * 1.5), 111u) + 0.9 * gradientNoise(vec3(at * 2.6, t * 2.0), 112u);
            outColor = vec4(inLight, inSheet.w * smoothstep(0.0, 0.45, spots + 0.45 - 0.9 * r2) * (1.0 - r2));
            return;
        }
        float ragged = 0.75 + 0.6 * gradientNoise(vec3(inCorner * 1.7 + inSheet.xy, t * 0.35), 94u);
        outColor = vec4(inLight, inSheet.w * (1.0 - r2) * (1.0 - r2) * ragged);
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
    vec3 body = vec3(0.10, 0.22, 0.24) * inLight;

    // above the lip it is still the river (water.frag): dark, and the sky in it
    float calm = smoothstep(1.5, 9.0, inCorner.y);
    if (calm > 0.0) {
        vec2 xz = inRelPos.xz + cameraWorld(scene).xz;
        vec2 slope = 0.05 * gradientNoiseSlope(vec3(xz * 0.06, t * 0.15), 78u).xy + 0.016 * gradientNoiseSlope(vec3(xz * 0.35, t * 0.6), 77u).xy;
        vec3 n = normalize(vec3(-slope.x, 1.0, -slope.y)), v = normalize(-inRelPos);
        vec3 r = reflect(-v, n);
        r.y = abs(r.y) + 1e-3;
        float fresnel = 0.02 + 0.98 * pow(1.0 - max(dot(n, v), 0.0), 5.0);
        vec3 river = mix(vec3(0.035, 0.06, 0.055) * skyLevel(SKY_LIGHT), skyColor(normalize(r), SKY_LIGHT), fresnel);
        body = mix(body, river, calm);
        white *= 1.0 - calm;
    }
    vec3 color = mix(body, vec3(0.86, 0.90, 0.93) * inLight, white);
    outColor = vec4(sceneFog(color, inRelPos, scene), solid * inSheet.w);
}
