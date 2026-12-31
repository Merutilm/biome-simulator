#version 460
#extension GL_GOOGLE_include_directive : require
//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// Fullscreen triangle at the far plane (z = 1): with LESS_OR_EQUAL it only fills pixels no geometry covered.

#include "scene_common.glsl"
#include "wind.glsl"
#include "night_events.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
// homogeneous point on the ray (camera at the origin): linear in screen space, divided per fragment
layout (location = 0) out vec4 outFarPoint;

// the shooting star of the moment (Meteor): from and s since its start, along and its reach, duration, brightness and tail
layout (location = 1) flat out vec4 outMeteorFrom;
layout (location = 2) flat out vec4 outMeteorAlong;
layout (location = 3) flat out vec3 outMeteorLight;

// moonVeil
layout (location = 4) flat out float outVeil;

void main() {
    vec2 ndc = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0;
    gl_Position = vec4(ndc, 1.0, 1.0);

    // only its direction counts; at the far plane, 300 km away, the inverse has no digits left
    outFarPoint = inverse(scene.viewProj) * vec4(ndc, 0.5, 1.0);

    // another sky every 2 km
    SkyLight sky = SKY_LIGHT;
    float time = scene.cameraFrac.w, open = nightFactor(sky.sunDir) * (1.0 - sky.overcast);
    Meteor m = meteorAt(time, worldSeed(scene) + uint(scene.cameraChunk.x >> 5) * 31u + uint(scene.cameraChunk.z >> 5) * 17u);
    outMeteorFrom = vec4(m.from, m.since);
    outMeteorAlong = vec4(m.along, m.reach);
    outMeteorLight = vec3(m.duration, m.since > 0.0 && m.since < m.duration + 5.0 * m.tail ? m.bright * open * (1.0 - 0.4 * sky.moonLight) : 0.0, m.tail);
    outVeil = moonVeil(sky, stormLevel(scene), time, worldSeed(scene));
}
