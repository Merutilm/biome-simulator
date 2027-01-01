#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-26.
//
// Sea surface: 0.5 m cells to 16 m from the camera, then belts of cells of twice the size each up to the view distance. The
// vertices lie on a lattice in the world: the waves keep their shape while one walks.
// Inland water: GRID_QUADS^2 quads centred on the camera, cells growing quartically.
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
#define NEAR_WATER_BINDING 11
#include "near_water.glsl"
#include "shore_climb.glsl"

layout (location = 0) out vec3 outRelPos;
layout (location = 1) out vec3 outWorldPos;
layout (location = 2) out vec3 outNormal;
layout (location = 3) out float outWaveFade;
layout (location = 4) out float outSwamp; // < 0: sea; >= 0: inland grid, swamp weight (swamp water from 0.5)
layout (location = 6) flat out int outFalls;  // header of the list of falling water

// sea: height of the storm waves; inland: of the waves of a pool
layout (location = 7) out float outLift;
layout (location = 8) out float outShare; // sea: of a period of the waves at the shore that a cell takes

// sea: m above the sea that a wave has to climb to get here, shoreClimb
layout (location = 10) out float outClimb;

// shoreShift and shoreSet of the sea: wider than the cells, a pixel need not compute them
layout (location = 9) out vec4 outBreakers;
layout (location = 5) out float outRiver; // inland grid: river / lake weight (drawn above 0.5); sea: share of the breakers that a river and the frost leave

float gridCoordinate(int i, float radius) {
    float u = float(i) / float(GRID_QUADS / 2) - 1.0; // -1 .. 1
    float linear = INNER_CELL * float(GRID_QUADS / 2);  // reached by the linear term at |u| = 1
    return sign(u) * (linear * abs(u) + (radius - linear) * pow(abs(u), 4.0));
}

// half the side of each belt in its own cells, all even: GPCWater::SEA_BELTS. The cells of belt i are INNER_CELL * 2^i wide
const int SEA_BELTS[11] = int[](32, 32, 32, 32, 28, 26, 24, 24, 22, 18, 16);

/** Size (m) of the cells of the sea at a point this far (m, along the longer axis) from the camera, without the steps between the belts. */
float seaCellAt(float away) { return max(INNER_CELL, away / 15.0); }

/**
 * Lower corner of a quad, relative to the middle, left: number of the ones after it. Ring after ring from the outside inwards:
 * the surface is blended without writing depth, so what lies farther away has to come first; row after row the waves were cut
 * into teeth. Rings and not rows from both sides: the waves of a storm move the rows by metres.
 */
ivec2 quadFromOutside(int left) {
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

/** Middle of a belt with cells of this size: each of its edges lies on the lattice of the next belt. */
vec2 beltMiddle(vec2 eye, float size) { return floor(eye / (2.0 * size) + 0.5) * 2.0 * size; }

/** Whether a sphere around rel (from the camera) lies beside the picture. */
bool besidePicture(vec3 rel, float around) {
    mat4 rows = transpose(scene.viewProj);
    for (int i = 0; i < 4; ++i) {
        vec4 plane = rows[3] + ((i & 1) == 0 ? rows[i >> 1] : -rows[i >> 1]);
        if (dot(plane, vec4(rel, 1.0)) < -around * length(plane.xyz)) return true;
    }
    return false;
}

/** The six corners of the two triangles of a quad, other: split along the other diagonal. */
ivec2 cornerOf(int i, bool other) {
    const ivec2 CORNERS[6] = ivec2[](ivec2(0, 0), ivec2(1, 0), ivec2(1, 1), ivec2(0, 0), ivec2(1, 1), ivec2(0, 1));
    return other ? ivec2(1 - CORNERS[i].y, CORNERS[i].x) : CORNERS[i];
}

/** Position of the i-th corner of the k-th quad of the sea. false: this quad is not needed. radius: where the sea ends (m). */
bool seaVertex(int k, int i, vec3 eye, float radius, float sea, out vec2 xz) {
    int belt = SEA_BELTS.length() - 1, inside = 0;
    [[dont_unroll]] for (; belt > 0; --belt) {
        // the finer belts inside fill the hole of this one, which lies up to one cell beside its middle
        inside = SEA_BELTS[belt - 1] / 2 - 1;
        int quads = 4 * (SEA_BELTS[belt] * SEA_BELTS[belt] - inside * inside);
        if (k < quads) break;
        k -= quads;
    }
    int reach = SEA_BELTS[belt];
    ivec2 cell = quadFromOutside(4 * reach * reach - 1 - k);
    float size = INNER_CELL * exp2(float(belt));
    vec2 middle = beltMiddle(eye.xz, size);
    xz = eye.xz;
    if (belt > 0) {
        ivec2 hole = cell - ivec2(round((beltMiddle(eye.xz, 0.5 * size) - middle) / size));
        if (all(greaterThanEqual(hole, ivec2(-inside - 1))) && all(lessThanEqual(hole, ivec2(inside)))) return false;
    }

    // the waves move the water, those of a storm by metres
    bool last = belt == SEA_BELTS.length() - 1;
    vec2 rel = middle + (vec2(cell) + 0.5) * size - eye.xz;
    if (!last && besidePicture(vec3(rel.x, SEA_LEVEL - eye.y, rel.y), 0.75 * size + (sea > 0.0 ? 18.0 : 3.0))) return false;

    // the crests of the waves of the shore run along the lines of equal depth: split across them, the quads would cut them into teeth
    vec2 centre = eye.xz + rel;
    int level = surfaceLevel(centre);
    float apart = max(size, 2.0), ground = surfaceHeight(centre, level);
    bool other = (surfaceHeight(centre + vec2(apart, 0.0), level) - ground) * (surfaceHeight(centre + vec2(0.0, apart), level) - ground) > 0.0;

    // no gaps to the belt around it, which has only every second of these corners
    cell += cornerOf(i, other);
    ivec2 odd = cell & 1;
    if (!last && abs(cell.x) == reach) cell.y -= odd.y;
    if (!last && abs(cell.y) == reach) cell.x -= odd.x;
    vec2 at = middle + vec2(cell) * size;
    if (last) at = mix(at, eye.xz + sign(vec2(cell)) * radius, equal(abs(cell), ivec2(reach)));
    xz = clamp(at, eye.xz - radius, eye.xz + radius);
    return true;
}

void main() {
    bool swamp = (gl_InstanceIndex & 1) == 1;

    // inland water is nearly flat and hides little of itself; row after row it is drawn faster
    int quad = gl_VertexIndex / 6;
    ivec2 cell = ivec2(quad % GRID_QUADS, quad / GRID_QUADS) + cornerOf(gl_VertexIndex % 6, false);
    outFalls = fallingHeader(gl_InstanceIndex >> 1);
    outLift = outShare = outClimb = 0.0;
    outBreakers = vec4(0.0);

    // m, as far before its place the water still wins against the ground
    float ahead = 0.0;

    vec3 cam = cameraWorld(scene);
    vec2 centre = floor(cam.xz / INNER_CELL) * INNER_CELL, xz;
    if (swamp) {
        xz = centre + vec2(gridCoordinate(cell.x, SWAMP_RADIUS), gridCoordinate(cell.y, SWAMP_RADIUS));
    } else if (!seaVertex(quad, gl_VertexIndex % 6, cam, detailReach(scene) * 1.55, seaState(gl_InstanceIndex >> 1), xz)) {
        outRelPos = outWorldPos = outNormal = vec3(0.0);
        outWaveFade = outSwamp = outRiver = 0.0;
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }

    float dist = length(xz - cam.xz);
    float fade = 1.0 - smoothstep(150.0, 600.0, dist);
    vec3 normal;
    vec3 world;
    SurfaceSample column;
    if (swamp) {
        column = surfaceAt(xz);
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
        float depth = 100.0, share = 0.0, noise = 0.0;

        // how much of the waves a river leaves
        float left = 1.0;
        if (dist < 600.0 + 2400.0 * step(0.001, sea)) {
            column = surfaceAt(xz);
            depth = SEA_LEVEL - column.height;
            left = shoreAtRiver(column.water, floodAt(xz).z);

            // the water runs up the ground that is drawn (water.frag)
            if (depth > -5.0 && depth < 9.0 && dist < 300.0) noise = (1.0 - smoothstep(5.0, 9.0, depth)) * (1.0 - smoothstep(200.0, 300.0, dist)) * groundNoise(vec3(xz.x, SEA_LEVEL, xz.y), column, worldSeed(scene));
        }

        // at a cliff the water keeps its waves up to the wall and into it
        if (depth < shoreDepth(sea) && dist < 500.0) {
            float ground = depth, lowest = depth, rivers = column.water.kind == WATER_RIVER ? max(column.water.weight, floodAt(xz).z) : 0.0;
            vec2 slope = vec2(0.0);
            [[dont_unroll]] for (int i = 0; i < 6; ++i) {
                float a = 1.0472 * float(i);
                vec2 side = vec2(cos(a), sin(a));
                SurfaceSample around = surfaceAt(xz + 7.0 * side);
                float beside = SEA_LEVEL - around.height;
                if (around.water.kind == WATER_RIVER) rivers += max(around.water.weight, floodAt(xz + 7.0 * side).z);
                slope += beside * side / 21.0;
                lowest = min(lowest, beside);

                // step by step: with a jump from shallow to deep the water stood in teeth before the wall
                depth = max(depth, mix(ground, beside, smoothstep(2.0, 8.0, beside - max(ground, 0.0))));
            }

            // by how much of a period the phase of shoreWaves changes over a cell, along the steeper of its sides
            vec2 away = abs(xz - cam.xz);
            share = max(abs(slope.x), abs(slope.y)) * seaCellAt(max(away.x, away.y)) * shoreDelay(ground, sea) / shorePeriod(sea);

            // the waves of a storm do not end at the edge of the river, which is a texel wide, like a wall
            left = min(left, shoreAtRiver(rivers / 7.0 + 0.1));

            // no breakers at the foot of a wall
            if (depth > 0.0) near *= smoothstep(-9.0, -4.0, lowest);
        }

        // the ice of a frozen sea lies still at the shore: no breakers, and nothing runs up the beach
        float shore = depth < shoreDepth(sea) ? left * shoreThaw(column.temperature) : left;
        near *= shore;
        outBreakers = vec4(shoreShift(xz), shoreSet(xz, scene.cameraFrac.w));
        float storm = left * stormShare(depth, sea);
        WaveSum waves = seaWaves(xz, scene.cameraFrac.w, left * fade * smoothstep(0.5, SHORE_DEPTH, depth), storm, dist);
        normal = waves.normal;
        outLift = storm > 0.0 ? waves.offset.y : 0.0;
        if (near > 0.0 && depth < shoreDepth(sea) && depth > -5.0) {
            float ground = noise - depth;

            // the noise of the ground at its own height, as the mesh has it
            if (ground > 0.3 && dist < 300.0) ground = mix(-depth, groundNear(xz, column, ground), (1.0 - smoothstep(5.0, 9.0, depth)) * (1.0 - smoothstep(200.0, 300.0, dist)));
            float breakers = shoreWaves(outBreakers.z, depth, seaClock(gl_InstanceIndex >> 1), sea);
            ShoreSheet sheet = ground > -SHEET_ENDS ? shoreSheet(xz, breakers, outBreakers.w, depth, sea) : ShoreSheet(0.0, 0.0, 0.0, 0.0);

            // m, higher up this wave leaves nothing that could be seen; the way up is looked for only below it
            float cellSize = seaCellAt(max(abs(xz.x - cam.x), abs(xz.y - cam.z))), highest = 1.05 * sheet.top + 0.15 + 0.35 * cellSize;
            if (ground > 0.0) {
                outClimb = ground < highest && dist < SAND_REACH ? knownClimb(scene.cameraFrac.xz + xz - cam.xz) : -1.0;
                if (outClimb < 0.0) outClimb = ground < highest ? shoreClimb(xz, ground, COARSE_CLIMB_RAYS) : ground;
            }
            float height = shoreWave(breakers, outBreakers.w, sheet, depth, -ground, outClimb, sea, share).height;
            if (ground > 0.0) {
                // a skin over all the sand that waves may reach, a little above it: each pixel finds out by itself how much water
                // stands there (water.frag), the triangles would cut so thin a sheet into pieces
                height = max(height, ground) + 0.03 + 0.03 * cellSize;

                // the crowns of small dunes would become spikes between cells that are wider than they
                height = min(height, mix(9.0, 1.2, smoothstep(50.0, 90.0, dist)) - depth);
                height -= 3.0 * max(min(outClimb, ground + 1.5) - highest, 0.0);
            }
            waves.offset.y += near * height;

            // the triangles of the ground lie some cm beside its own height: without this they would cut holes into so thin a sheet
            ahead = near * 0.3 * smoothstep(-1.0, -0.2, ground);
        }
        world = vec3(xz.x, SEA_LEVEL, xz.y) + waves.offset;
        outSwamp = -1.0;
        outRiver = shore;
        outShare = share;
    }
    vec3 rel = world - cam;
    outRelPos = rel;
    outWorldPos = world;
    outNormal = normal;
    outWaveFade = fade;
    gl_Position = scene.viewProj * vec4(rel, 1.0);
    if (ahead > 0.0) {
        vec4 nearer = scene.viewProj * vec4(rel * (1.0 - min(ahead / length(rel), 0.5)), 1.0);
        if (nearer.w > 0.01) gl_Position.z = nearer.z / nearer.w * gl_Position.w;
    }
}
