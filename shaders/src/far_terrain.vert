#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.6 on 2026-12-28.
//
// The land beyond the chunks (far_terrain.glsl). A block of 32 x 32 cells is 32 strips, one per instance. Toward the end of
// its level the odd vertices move onto the even ones: the grid is that of the next level there, without a crack.

#include "scene_common.glsl"
#include "density.glsl"
#include "climate.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
#define SURFACE_BINDING 0
#include "surface_cache.glsl"
#include "far_terrain.glsl"

layout (location = 0) out vec3 outRelPos;
layout (location = 1) flat out int outLevel;
out float gl_ClipDistance[1];

void main() {
    // GPCFarTerrain::Block
    int level = gl_InstanceIndex >> 15;
    ivec2 block = ivec2(gl_InstanceIndex >> 10, gl_InstanceIndex >> 5) % 32 - 16;
    int row = gl_InstanceIndex % FAR_BLOCK;
    ivec2 camera = scene.cameraChunk.xz * 64 + ivec2(floor(scene.cameraFrac.xz));
    ivec2 texel = ((camera >> level >> 5) + block) * FAR_BLOCK + ivec2(gl_VertexIndex >> 1, row + (gl_VertexIndex & 1));
    float size = float(1 << level);

    vec2 xz = vec2(texel) * size;
    xz -= vec2(texel & 1) * size * farMorph(xz, level);
    float ground = surfaceHeight(xz, level);
    vec3 cam = cameraWorld(scene);
    vec3 rel = vec3(xz.x, max(ground, farWater(xz, ground, level)), xz.y) - cam;

    // among the chunks it only shows through where one of them is still missing
    bool covered = insideDetail(rel + cam, 0.5, scene);
    if (covered) rel.y = ground - 12.0 - cam.y;
    outRelPos = rel;
    outLevel = level;

    // close to the camera the chunks are always there, and through the mouth of a cave one would look at it from inside
    gl_ClipDistance[0] = length(rel.xz) - min(600.0, 0.4 * detailReach(scene));

    // the Earth is round, the air bends the light a little after it: mountains sink behind the horizon
    const float RADIUS = 7430000.0;
    float beyond = max(length(rel.xz) - 1.6 * detailReach(scene), 0.0);
    rel.y -= beyond * beyond / (2.0 * RADIUS);
    gl_Position = scene.viewProj * vec4(rel, 1.0);
    if (covered) gl_Position.z = mix(gl_Position.w, gl_Position.z, 0.7);
}
