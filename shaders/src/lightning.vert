#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
//
// A bolt of lightning (src/app/Lightning.hpp): the channel from the clouds to the ground and branches that leave it on the
// way down, strips of quads that face the camera. The place and the brightness come with the data of the frame.

#include "scene_common.glsl"
#include "density.glsl"
#include "frame_data.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (std430, set = 0, binding = 0) readonly buffer Frames { FrameData frames[]; };

layout (location = 0) out float outAcross; // -1 .. 1
layout (location = 1) out vec3 outColor;

// GPCLightning
const int CHANNEL = 160;
const int BRANCHES = 16;
const int BRANCH = 24;

uint dice;

float share(int k) { return float((hashLattice(ivec3(k, 61, 7), dice) >> 8) & 1023u) / 1023.0; }

/** m sideways from the straight line at a height, u: 0 the ground .. 1 the clouds. line: another one for each branch */
vec2 jagged(float u, float line, float span) {
    vec2 sum = vec2(0.0);
    float size = 0.075, frequency = 3.0;
    for (int i = 0; i < 5; ++i) {
        sum += size * vec2(gradientNoise(vec3(u * frequency, line, float(i)), dice), gradientNoise(vec3(u * frequency, line + 40.5, float(i)), dice));
        size *= 0.52;
        frequency *= 2.7;
    }
    return 2.2 * span * sum;
}

/** Point of the channel (m from its foot). */
vec3 channelAt(float u, float height) {
    vec2 lean = 0.35 * height * (vec2(share(1), share(2)) - 0.5);
    vec2 aside = lean * u + jagged(u, 0.5, height) * smoothstep(0.0, 0.08, u);
    return vec3(aside.x, u * height, aside.y);
}

/** Point of a branch, v: 0 where it leaves the channel .. 1. */
vec3 branchAt(int k, float v, float height) {
    float from = 0.18 + 0.75 * share(10 + 4 * k), angle = 6.2831853 * share(11 + 4 * k);
    float reach = height * (0.08 + 0.26 * share(12 + 4 * k) * share(12 + 4 * k)) * smoothstep(0.0, 0.35, from);
    vec3 start = channelAt(from, height);
    vec2 aside = jagged(v * 0.3, 3.5 + 2.0 * float(k), reach * 2.0) * smoothstep(0.0, 0.15, v);
    return start + reach * v * vec3(0.75 * cos(angle), -0.75, 0.75 * sin(angle)) + vec3(aside.x, 0.0, aside.y);
}

void main() {
    const vec2 CORNERS[6] = vec2[](vec2(0, -1), vec2(1, -1), vec2(1, 1), vec2(0, -1), vec2(1, 1), vec2(0, 1));
    FrameData fd = frames[gl_InstanceIndex];
    outAcross = 0.0;
    outColor = vec3(0.0);
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0); // culled unless drawn
    float light = fd.lightning.w;
    dice = uint(fd.lightningForm.x);
    if (light <= 0.0 || fd.lightningForm.y < 0.5) return;
    vec2 corner = CORNERS[gl_VertexIndex % 6];
    int quad = gl_VertexIndex / 6;
    float height = max(fd.lightningForm.w + 250.0 - (fd.lightning.y + cameraWorld(scene).y), 300.0);
    vec3 a, b;
    float radius, bright;
    if (quad < CHANNEL) {
        a = channelAt(float(quad) / float(CHANNEL), height);
        b = channelAt(float(quad + 1) / float(CHANNEL), height);
        radius = 1.6;
        bright = 1.0;
    } else {
        int k = (quad - CHANNEL) / BRANCH, part = (quad - CHANNEL) % BRANCH;
        float v = float(part) / float(BRANCH);
        a = branchAt(k, v, height);
        b = branchAt(k, v + 1.0 / float(BRANCH), height);
        radius = 1.0 - 0.6 * v;

        // only the first flash runs through the branches
        bright = 0.5 * (1.0 - v) * smoothstep(0.25, 0.7, light);
    }
    vec4 first = scene.viewProj * vec4(fd.lightning.xyz + a, 1.0), last = scene.viewProj * vec4(fd.lightning.xyz + b, 1.0);
    if (first.w < 1.0 || last.w < 1.0) return;
    vec4 at = corner.x < 0.5 ? first : last;

    // at least some pixels wide: half of the picture is 1
    float aspect = length(vec3(scene.viewProj[0][1], scene.viewProj[1][1], scene.viewProj[2][1])) /
                   length(vec3(scene.viewProj[0][0], scene.viewProj[1][0], scene.viewProj[2][0]));
    vec2 along = (last.xy / last.w - first.xy / first.w) * vec2(aspect, 1.0);
    vec2 side = normalize(vec2(-along.y, along.x) + vec2(1e-7, 0.0)) / vec2(aspect, 1.0);
    float scale = length(vec3(scene.viewProj[0][1], scene.viewProj[1][1], scene.viewProj[2][1]));
    float wide = max(5.0 * radius * scale / at.w, 0.0060 * radius);
    gl_Position = at + vec4(side * corner.y * wide * at.w, 0.0, 0.0);
    outAcross = corner.y;

    // the rain between dims it
    float away = length(fd.lightning.xyz + a);
    outColor = vec3(0.80, 0.86, 1.0) * 60.0 * bright * light * exp(-away / 7000.0);
}
