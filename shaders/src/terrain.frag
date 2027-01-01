#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
#extension GL_EXT_ray_query : require
//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-27.
//
// Terrain fragment: shading in terrain_shading.glsl (shared with the water reflections), then fog.

#include "terrain_common.glsl"
#include "scene_common.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (set = 0, binding = 2) uniform accelerationStructureEXT tlas;
#define MAT_BINDING 3
#define GI_BINDING 5
#define SURFACE_BINDING 6
#define FOOTPRINT_BINDING 9
#define SHADE_BINDING 10
#define NEAR_WATER_BINDING 11

#include "terrain_shading.glsl"

layout (location = 0) in vec3 inRelPos;
layout (location = 1) in vec3 inWorldPos;
layout (location = 2) in vec3 inNormal;

layout (location = 0) out vec4 outColor;

void main() {
    bool final;
    vec3 dpdx = dFdx(inRelPos);
    vec3 dpdy = dFdy(inRelPos);
    vec3 across = cross(dpdx, dpdy);

    // the side that is seen is the outer one
    vec3 n = supportedNormal(normalize(inNormal), dot(across, inRelPos) > 0.0 ? -across : across);
    vec3 color = shadeTerrainEx(inRelPos, n, dpdx, dpdy, true, final);
    outColor = vec4(final ? color : sceneFog(color, inRelPos, scene), shadowAlpha);
}
