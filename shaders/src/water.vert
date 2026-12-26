#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-27.
//
// Sea surface: GRID_QUADS^2 quads centred on the camera, uniform 0.5 m cells near the camera growing quartically to
// the view distance. The centre snaps to the 0.5 m lattice so near vertices stay fixed in the world (no swimming).
// Gerstner displacement near the camera, fading to a flat plane by ~600 m (normal-map waves take over in water.frag).

#include "scene_common.glsl"
#include "density.glsl"
#include "water_waves.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
#define SURFACE_BINDING 7
#include "surface_cache.glsl"
#define FALLING_BINDING 10
#include "falling_water.glsl"

layout (location = 0) out vec3 outRelPos;
layout (location = 1) out vec3 outWorldPos;
layout (location = 2) out vec3 outNormal;
layout (location = 3) out float outWaveFade;
layout (location = 4) out float outSwamp; // < 0: sea; >= 0: inland grid, swamp weight (swamp water from 0.5)
layout (location = 6) flat out int outFalls;  // header of the list of falling water
layout (location = 5) out float outRiver; // inland grid: river / lake weight (drawn above 0.5)

// inland water grid (instance 1): swamps (base height + SWAMP_WATER_OFFSET), rivers and lakes (their own level);
// the carved ground hides the surface wherever it rises above the level
const float SWAMP_RADIUS = 2400.0;

const int GRID_QUADS = 192; // GPCWater::GRID_QUADS
const float INNER_CELL = 0.5;

float gridCoordinate(int i, float radius) {
    float u = float(i) / float(GRID_QUADS / 2) - 1.0; // -1 .. 1
    float linear = INNER_CELL * float(GRID_QUADS / 2);  // reached by the linear term at |u| = 1
    return sign(u) * (linear * abs(u) + (radius - linear) * pow(abs(u), 4.0));
}

void main() {
    const ivec2 CORNERS[6] = ivec2[](ivec2(0, 0), ivec2(1, 0), ivec2(1, 1), ivec2(0, 0), ivec2(1, 1), ivec2(0, 1));
    int quad = gl_VertexIndex / 6;
    ivec2 cell = ivec2(quad % GRID_QUADS, quad / GRID_QUADS) + CORNERS[gl_VertexIndex % 6];
    bool swamp = (gl_InstanceIndex & 1) == 1;
    outFalls = fallingHeader(gl_InstanceIndex >> 1);
    float radius = swamp ? SWAMP_RADIUS : viewDistance(scene) * 1.5;

    vec3 cam = cameraWorld(scene);
    vec2 centre = floor(cam.xz / INNER_CELL) * INNER_CELL;
    vec2 xz = centre + vec2(gridCoordinate(cell.x, radius), gridCoordinate(cell.y, radius));

    float dist = length(xz - cam.xz);
    float fade = 1.0 - smoothstep(150.0, 600.0, dist);
    vec3 normal;
    vec3 world;
    if (swamp) {
        SurfaceSample column = surfaceAt(xz);
        InlandWater water = column.water;
        float base = column.height;
        float swampW = swampWeight(base, swampShare(column.zone));
        bool river = swampW < 0.5 && water.kind != WATER_NONE;
        // outside any water the vertex sinks below the ground, so triangles that straddle a bank slope under it
        // instead of lifting a sheet of water over the land
        float level = river ? water.level : swampW >= 0.5 ? base + SWAMP_WATER_OFFSET : base - 3.0;

        // the pool of a waterfall reaches into the rock below the lip: its edge lies behind the falling water
        float u = max(abs(float(cell.x) / float(GRID_QUADS / 2) - 1.0), abs(float(cell.y) / float(GRID_QUADS / 2) - 1.0));
        float size = INNER_CELL + 4.0 * radius * u * u * u / float(GRID_QUADS / 2);
        int falls = river && size < 40.0 ? int(fallingPlaces[outFalls].lip.x) : 0;
        [[dont_unroll]] for (int k = 1; k <= falls; ++k) {
            FallingPlace fall = fallingPlaces[outFalls + k];
            vec2 into = fall.direction.xy, from = xz - fall.lip.xz;
            float along = dot(from, into);
            bool foot = along < 1.5 * size && along > -40.0 && abs(dot(from, vec2(-into.y, into.x))) < fall.lip.w + 60.0;
            if (foot && level < fall.lip.y + 1.0) level = min(level, fall.direction.z);
        }
        world = vec3(xz.x, level, xz.y);
        normal = vec3(0.0, 1.0, 0.0);
        outSwamp = swampW;
        outRiver = river ? water.weight : 0.0;
        fade = 0.0;
    } else {
        // on the shallow ground the waves of the shore take over (water.frag computes their normals)
        float near = 1.0 - smoothstep(35.0, 100.0, dist);
        float depth = dist < 600.0 ? SEA_LEVEL - surfaceAt(xz).height : SHORE_DEPTH;
        vec3 offset = gerstner(xz, scene.cameraFrac.w, fade * smoothstep(0.5, SHORE_DEPTH, depth), normal);
        if (near > 0.0 && depth < SHORE_DEPTH && depth > -3.0) offset.y += near * shoreWave(xz, depth, scene.cameraFrac.w).height;
        world = vec3(xz.x, SEA_LEVEL, xz.y) + offset;
        outSwamp = -1.0;
        outRiver = 0.0;
    }
    vec3 rel = world - cam;
    outRelPos = rel;
    outWorldPos = world;
    outNormal = normal;
    outWaveFade = fade;
    gl_Position = scene.viewProj * vec4(rel, 1.0);
}
