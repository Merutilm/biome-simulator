#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-26.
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
#include "river_flow.glsl"

layout (location = 0) out vec3 outRelPos;
layout (location = 1) out vec3 outWorldPos;
layout (location = 2) out vec3 outNormal;
layout (location = 3) out float outWaveFade;
layout (location = 4) out float outSwamp; // < 0: sea; >= 0: inland grid, swamp weight (swamp water from 0.5)
layout (location = 6) flat out int outFalls;  // header of the list of falling water

// sea: height of the storm waves; inland: of the waves of a pool
layout (location = 7) out float outLift;
layout (location = 5) out float outRiver; // inland grid: river / lake weight (drawn above 0.5)

float gridCoordinate(int i, float radius) {
    float u = float(i) / float(GRID_QUADS / 2) - 1.0; // -1 .. 1
    float linear = INNER_CELL * float(GRID_QUADS / 2);  // reached by the linear term at |u| = 1
    return sign(u) * (linear * abs(u) + (radius - linear) * pow(abs(u), 4.0));
}

/** Size (m) of the cells of the grid at gridCoordinate(i, radius). */
float gridCell(int i, float radius) {
    float u = abs(float(i) / float(GRID_QUADS / 2) - 1.0);
    return INNER_CELL + 4.0 * (radius - INNER_CELL * float(GRID_QUADS / 2)) * u * u * u / float(GRID_QUADS / 2);
}

/**
 * Lower corner of the k-th quad, relative to the middle: ring after ring from the outside inwards. The surface is blended
 * without writing depth, so what lies farther away has to come first; row after row the waves were cut into teeth. Rings
 * and not rows from both sides: the waves of a storm move the rows by metres.
 */
ivec2 quadFromOutside(int k) {
    int left = GRID_QUADS * GRID_QUADS - 1 - k;

    // ring r holds 4 (2 r + 1) quads, the ones inside it 4 r^2. The root may be off by its last bit
    int r = int(sqrt(float(left)) * 0.5);
    if (4 * r * r > left) --r; else if (4 * (r + 1) * (r + 1) <= left) ++r;
    int along = left - 4 * r * r, side = along / (2 * r + 1);
    along = along % (2 * r + 1) - r;
    if (side == 0) return ivec2(along - 1, -r - 1);
    if (side == 1) return ivec2(r, along - 1);
    if (side == 2) return ivec2(-along, r);
    return ivec2(-r - 1, -along);
}

void main() {
    const ivec2 CORNERS[6] = ivec2[](ivec2(0, 0), ivec2(1, 0), ivec2(1, 1), ivec2(0, 0), ivec2(1, 1), ivec2(0, 1));
    bool swamp = (gl_InstanceIndex & 1) == 1;

    // inland water is nearly flat and hides little of itself; row after row it is drawn faster
    int quad = gl_VertexIndex / 6;
    ivec2 cell = (swamp ? ivec2(quad % GRID_QUADS, quad / GRID_QUADS) : GRID_QUADS / 2 + quadFromOutside(quad)) + CORNERS[gl_VertexIndex % 6];
    outFalls = fallingHeader(gl_InstanceIndex >> 1);
    outLift = 0.0;
    float radius = swamp ? SWAMP_RADIUS : detailReach(scene) * 1.55;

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

        // outside any water the vertex sinks below the ground, so triangles that straddle a bank slope under it
        // instead of lifting a sheet of water over the land
        float stands = swampW > 0.3 ? smoothstep(0.3, 0.7, swampW) * swampStandingAt(xz) : 0.0;
        float still = swampLevel(base, stands);

        // a river through a swamp keeps its level over its low bed: swamp water only where it stands higher
        bool river = water.kind != WATER_NONE && (stands <= 0.0 || water.level > still);
        float level = river ? water.level : still;

        // the pool of a waterfall reaches into the rock below the lip: its edge lies behind the falling water
        float u = max(abs(float(cell.x) / float(GRID_QUADS / 2) - 1.0), abs(float(cell.y) / float(GRID_QUADS / 2) - 1.0));
        float size = inlandCell(u);
        int falls = river && size < 40.0 ? int(fallingPlaces[outFalls].lip.x) : 0;
        [[dont_unroll]] for (int k = 1; k <= falls; ++k) {
            FallingPlace fall = fallingPlaces[outFalls + k];
            vec2 into = fall.direction.xy, from = xz - fall.lip.xz;
            float along = dot(from, into);
            float reach = fallingReach(fall.lip.y - fall.direction.z), across = abs(dot(from, vec2(-into.y, into.x)));
            if (along >= 1.5 * size || along < -160.0 || across >= fall.lip.w + 60.0) continue;

            // only where the water falls: another river may run beside the pool, higher than it
            if (along > -reach - 4.0 - 1.5 * size && across < fall.lip.w + 6.0 + 1.5 * size && level < fall.lip.y + 1.0) {
                level = min(level, fall.direction.z);
            }
            if (level < fall.direction.z + 0.6) {

                // farther away the grid is too coarse for them, their normals stay (water.frag)
                float strength = poolStrength(xz, fall) * (1.0 - smoothstep(60.0, 140.0, dist));
                if (strength > POOL_CALM) outLift = poolWave(xz, fall, strength, scene.cameraFrac.w).height;
            }
        }

        // the waves of the rapids near the camera; where they may be frozen the ice lies flat (water.frag)
        if (river && dist < 90.0 && column.temperature - 0.0065 * max(level, 0.0) > LAKE_FREEZES) {
            float rapid = rapidShare(length(floodedFlow(flowAt(xz), floodAt(xz), water.weight))) * smoothstep(0.2, 1.0, level - base);
            if (rapid > 0.0) outLift += rapidWave(xz, scene.cameraFrac.w, rapid).z * (1.0 - smoothstep(50.0, 90.0, dist));
        }
        world = vec3(xz.x, level + outLift, xz.y);
        normal = vec3(0.0, 1.0, 0.0);
        outSwamp = river ? min(swampW, 0.4) : swampW;

        // over its banks, too
        float drawn = river && water.weight > 0.0 && water.weight < 0.5 ? max(water.weight, floodAt(xz).z) : water.weight;
        outRiver = river ? drawn : swampW >= 0.5 ? 1.0 : 0.0;
        fade = 0.0;
    } else {
        // on the shallow ground the waves of the shore take over (water.frag computes their normals)
        float sea = seaState(gl_InstanceIndex >> 1);
        float near = 1.0 - smoothstep(mix(35.0, 100.0, sea), mix(100.0, 400.0, sea), dist);
        float depth = 100.0, share = 0.0;

        // how much of the waves a river leaves
        float left = 1.0;
        if (dist < 600.0 + 2400.0 * step(0.001, sea)) {
            SurfaceSample column = surfaceAt(xz);
            depth = SEA_LEVEL - column.height;
            left = shoreAtRiver(column.water);
            near *= left;
        }

        // at a cliff the water keeps its waves up to the wall and into it
        if (depth < shoreDepth(sea) && dist < 500.0) {
            float ground = depth, lowest = depth;
            vec2 slope = vec2(0.0);
            [[dont_unroll]] for (int i = 0; i < 6; ++i) {
                float a = 1.0472 * float(i);
                vec2 side = vec2(cos(a), sin(a));
                float beside = SEA_LEVEL - surfaceAt(xz + 7.0 * side).height;
                slope += beside * side / 21.0;
                lowest = min(lowest, beside);
                if (beside > max(ground, 0.0) + 5.0) depth = max(depth, beside);
            }

            // by how much of a period the phase of shorePhase changes over a cell, along the steeper of its sides
            vec2 along = abs(slope) * vec2(gridCell(cell.x, radius), gridCell(cell.y, radius));
            share = max(along.x, along.y) * (ground > 0.0 ? 5.3 / sqrt(max(ground, 0.4)) : 3.5) / SHORE_PERIOD;

            // no breakers at the foot of a wall
            if (depth > 0.0) near *= smoothstep(-9.0, -4.0, lowest);
        }
        float storm = left * stormShare(depth, sea);
        WaveSum waves = seaWaves(xz, scene.cameraFrac.w, left * fade * smoothstep(0.5, SHORE_DEPTH, depth), storm, dist);
        normal = waves.normal;
        outLift = storm > 0.0 ? waves.offset.y : 0.0;
        if (near > 0.0 && depth < shoreDepth(sea) && depth > -4.0) waves.offset.y += near * shoreWaveOnGrid(xz, depth, scene.cameraFrac.w, sea, share);
        world = vec3(xz.x, SEA_LEVEL, xz.y) + waves.offset;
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
