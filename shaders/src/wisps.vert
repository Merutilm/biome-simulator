#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_ray_query : require
//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Breath of the animals in the cold: soft spots that face the eye. Webs of spiders: quads in their own plane.

#include "scene_common.glsl"
#include "wind.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
#define WISP_BINDING 0
#include "wisps.glsl"
layout (set = 0, binding = 1) uniform accelerationStructureEXT tlas;
#define HEADLAMP_BEAM_ONLY
#include "headlamp.glsl"

layout (location = 0) out vec3 outRelPos;

// -1 .. 1 across a breath, in radii of the spiral across a web
layout (location = 1) out vec2 outCorner;

// how much of the sun or the moon, and of the sky, gets here
layout (location = 2) out vec2 outReach;
layout (location = 3) out vec3 outLamp;
layout (location = 4) flat out vec3 outAcross;
layout (location = 5) flat out vec3 outUp;

// x: 0 breath, 1 + how wet with dew web; y: radius (m); z: how much there is of it; w: Wisp.up.w
layout (location = 6) flat out vec4 outKind;

// as far as the threads that hold a web reach, in radii of its spiral
const float HOLD = 1.6;

float openTo(vec3 rel, vec3 way) {
    rayQueryEXT q;
    rayQueryInitializeEXT(q, tlas, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT, 0xFF, rel + scene.cameraFrac.xyz, 0.02, way, 3000.0);
    while (rayQueryProceedEXT(q)) {
    }
    return rayQueryGetIntersectionTypeEXT(q, true) == gl_RayQueryCommittedIntersectionNoneEXT ? 1.0 : 0.0;
}

void main() {
    const vec2 CORNERS[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));
    Wisp it = wisps[gl_InstanceIndex];
    bool web = it.chunk.w > 0;
    vec2 corner = CORNERS[gl_VertexIndex % 6];
    vec3 middle = vec3(it.chunk.xyz - scene.cameraChunk.xyz) * 64.0 + it.place.xyz - scene.cameraFrac.xyz;
    vec3 across = it.across.xyz, up = it.up.xyz;
    if (web) {
        corner *= HOLD;

        // it breathes with the wind
        vec2 world = middle.xz + scene.cameraFrac.xz + vec2(scene.cameraChunk.xz) * 64.0;
        middle += normalize(cross(across, up)) * 0.012 * it.place.w * windGust(world, scene.cameraFrac.w) * sin(5.0 * scene.cameraFrac.w + 40.0 * it.up.w);
    } else {
        // behind the eye there is no way to look at it
        vec3 v = middle / max(length(middle), 0.05);
        across = normalize(cross(v, vec3(0.0, 1.0, 0.0)) + vec3(1e-4, 0.0, 0.0));
        up = cross(across, v);
    }
    vec3 rel = middle + it.place.w * (corner.x * across + corner.y * up);
    outRelPos = rel;
    outCorner = corner;
    outAcross = across;
    outUp = up;
    outKind = vec4(web ? 1.0 + float(it.chunk.w - 1) / 63.0 : 0.0, it.place.w, it.across.w, it.up.w);

    // the leaves that hold a web shall not decide about all of it
    vec3 at = mix(middle, rel, web ? 0.5 : 0.3);
    outReach = vec2(KEY_ON ? openTo(at, KEY_DIR) : 0.0, openTo(at, normalize(vec3(0.15, 1.0, 0.1))));
    vec3 l;
    float d;
    outLamp = headlampBeam(rel, l, d);
    gl_Position = scene.viewProj * vec4(rel, 1.0);
}
