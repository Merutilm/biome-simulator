#version 460
#extension GL_GOOGLE_include_directive : require
//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-26.
//
// Placeholder gradient sky until the Hillaire atmosphere LUTs (M5).

#include "scene_common.glsl"
#include "wind.glsl"
#include "night_events.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (location = 0) in vec4 inFarPoint;
layout (location = 1) flat in vec4 inMeteorFrom;
layout (location = 2) flat in vec4 inMeteorAlong;
layout (location = 3) flat in vec3 inMeteorLight;
layout (location = 4) flat in float inVeil;
layout (location = 0) out vec4 outColor;

void main() {
    vec3 dir = normalize(inFarPoint.xyz / inFarPoint.w);
    uint flags = cameraFlags(scene);
    if ((flags & CAMERA_IN_ROCK) != 0u) {
        outColor = vec4(vec3(0.0), 1.0);
        return;
    }
    SkyLight sky = SKY_LIGHT;

    // as dark as the deck of a storm before it: beside leaves and in the gaps of a crown a little of it shines past the clouds
    vec3 color = skyColorAt(dir, sky, cameraWorld(scene).y) * (1.0 - 0.7 * sky.overcast);
    if (inVeil > 0.0) color *= 1.0 + moonHalo(dir, sky.moonDir, inVeil, scene.cameraFrac.w);
    color += nightSky(dir, sky, cameraWorld(scene).y, scene.cameraFrac.w);
    if (inMeteorLight.y > 0.0) {
        Meteor m = Meteor(inMeteorFrom.xyz, inMeteorAlong.xyz, inMeteorAlong.w, inMeteorFrom.w, inMeteorLight.x, inMeteorLight.y, inMeteorLight.z);
        color += meteorLight(dir, m, length(dFdy(dir))) * smoothstep(0.03, 0.2, dir.y);
    }
    if ((flags & CAMERA_IN_WATER) != 0u) {
        // the water column ends nowhere: fully fogged. The mud comes without a jump
        float mud = waterMud(scene);
        color = mix(color, submergedGlow(dir, scene, sky), mud > 0.0 ? smoothstep(0.0, 0.1, mud) : 1.0);
    }

    // alpha 0 marks the sky: present.frag measures the sun's visibility with it. Under water there is none
    outColor = vec4(color, (flags & CAMERA_IN_WATER) != 0u ? 1.0 : 0.0);
}
