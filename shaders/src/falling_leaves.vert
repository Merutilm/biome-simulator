#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
#extension GL_EXT_ray_query : require
//
// Created by Claude Opus 5.6 on 2026-12-26.
//
// Petals of the cherry groves and leaves of the autumn forests on their way down: world-anchored points wrapped into a
// box around the camera like the motes of particles.vert, but opaque. Each one tumbles, swings and drifts with the gusts.
// A gale tears green leaves and twigs from the trees of all the other forests, too, and drives them along.
// One is there only if the way it has come leads back to a tree: none above the crowns or in the open.
// Instance 1: those that lie on the rivers and lakes below the trees, alone or in rafts, and drift with the water.

#include "scene_common.glsl"
#include "density.glsl"
#include "wind.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (set = 0, binding = 0) uniform accelerationStructureEXT tlas;

#define SURFACE_BINDING 1

// Constants::VEGETATION_INSTANCE_BIT
const uint VEGETATION_INSTANCE_BIT = 1u << 23;
#include "surface_cache.glsl"
#include "climate.glsl"

layout (location = 0) out vec2 outCorner;
layout (location = 1) out vec3 outColor;

const float BOX = 20.0;

uint hashU(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

vec3 hash3(uint i) {
    uint a = hashU(i), b = hashU(a ^ 0x68E31DA4u), c = hashU(b ^ 0xB5297A4Du);
    return vec3(float(a >> 8), float(b >> 8), float(c >> 8)) / 16777216.0;
}

float share(BiomeSample s, uint biome) {
    return s.primary == biome ? 1.0 - s.blend : s.secondary == biome ? s.blend : 0.0;
}

const uint RAFTS = 64u; // GPCFallingLeaves::FLOATING / LEAVES_PER_RAFT
const uint LEAVES_PER_RAFT = 8u;
const int RAFTS_PER_SIDE = 8;
const float RAFT_CELL = 3.0;

void floatingLeaf(uint id, vec2 corner) {
    if ((cameraFlags(scene) & (CAMERA_IN_ROCK | CAMERA_IN_WATER)) != 0u || scene.params.y > 4.0) return;
    float t = scene.cameraFrac.w;

    // cells fixed in the world, numbered from the chunk 0
    uint raft = id / LEAVES_PER_RAFT, number = id % LEAVES_PER_RAFT;
    vec2 origin = mod(vec2(scene.cameraChunk.xz), 48.0) * 64.0;
    ivec2 cell = ivec2(floor((origin + scene.cameraFrac.xz) / RAFT_CELL)) - RAFTS_PER_SIDE / 2 + ivec2(raft % uint(RAFTS_PER_SIDE), raft / uint(RAFTS_PER_SIDE));
    uint own = hashU(uint(cell.x & 1023) * 73856093u ^ hashU(uint(cell.y & 1023) * 19349663u ^ worldSeed(scene)));

    // every raft goes a part of the way, then another one takes its place
    const float STAY = 16.0;
    float clock = t / STAY + float(own & 1023u) / 1024.0, age = (fract(clock) - 0.5) * STAY;
    vec3 r = hash3(own ^ uint(int(floor(clock)) & 4095) * 0x9E3779B9u);
    vec3 l = hash3(own ^ (number + 1u) * 0x85EBCA6Bu ^ uint(int(floor(clock)) & 4095) * 0x5bd1e995u);
    uint members = r.z < 0.4 ? 3u + uint(r.z * 14.9) : r.z < 0.75 ? 1u : 0u;
    if (number >= members) return;
    vec2 home = (vec2(cell) + 0.15 + 0.7 * r.xy) * RAFT_CELL - origin;
    vec3 cam = cameraWorld(scene);
    vec2 world = home + vec2(scene.cameraChunk.xz) * 64.0;
    SurfaceSample column = surfaceAt(world);
    InlandWater water = column.water;
    if ((water.kind != WATER_RIVER && water.kind != WATER_LAKE) || water.weight < 0.6 || column.temperature - 0.0065 * max(water.level, 0.0) < 0.5) return;
    vec2 flow = flowAt(world);

    // rapids swallow them, and far from the shore there are none
    if (length(flow) > 0.8 || water.level - column.height > 1.6) return;
    BiomeSample bs = biomeSample(column.height, 1.0, column.temperature, column.humidity, column.zone, water);
    if (bs.primary == BIOME_HOT_SPRINGS || r.x > 2.2 * mix(TREE_COVER[bs.primary], TREE_COVER[bs.secondary], bs.blend)) return;

    // the still water of a lake: the wind pushes them a little
    vec2 at = home + (flow + 0.012 * WIND_DIRECTION) * age;
    float angle = 6.2831853 * l.x, turn = 6.2831853 * l.y + age * mix(-0.10, 0.10, l.z);
    if (number > 0u) at += vec2(cos(angle), sin(angle)) * (0.05 + 0.055 * float(number));
    at += 0.02 * vec2(sin(0.7 * t + angle), cos(0.6 * t + 3.0 * angle));
    vec3 rel = vec3(at.x - scene.cameraFrac.x, water.level + 0.008 + 0.0015 * float(number) - cam.y, at.y - scene.cameraFrac.z);
    float d = length(rel), rim = 0.5 * float(RAFTS_PER_SIDE - 1) * RAFT_CELL;
    float there = smoothstep(rim, 0.8 * rim, d) * smoothstep(0.3, 0.6, d) * smoothstep(0.5 * STAY, 0.44 * STAY, abs(age));
    bool petal = l.z < share(bs, BIOME_CHERRY);
    bool red = !petal && l.z < share(bs, BIOME_AUTUMN) + share(bs, BIOME_GINKGO);
    float size = (petal ? mix(0.010, 0.016, l.y) : mix(0.022, 0.042, l.y)) * there;
    vec4 centre = scene.viewProj * vec4(rel, 1.0);
    if (size <= 0.0 || centre.w <= 0.1) return;
    size = max(size, 1.2 / 1440.0 * centre.w / abs(scene.viewProj[1][1]) * 2.0 * there);

    // flat on the water, one edge a little up
    vec3 side = normalize(vec3(cos(turn), 0.10 * (l.x - 0.5), sin(turn))), along = normalize(vec3(-sin(turn), 0.16 * l.z, cos(turn)));
    vec3 n = cross(along, side);
    if (n.y < 0.0) n = -n;
    rayQueryEXT query;
    rayQueryInitializeEXT(query, tlas, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT, 0xFF, rel + scene.cameraFrac.xyz + vec3(0.0, 0.02, 0.0), 0.0, KEY_DIR, 40000.0);
    while (rayQueryProceedEXT(query)) {
    }
    float lit = rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionNoneEXT ? 1.0 : 0.0;

    // soaked: darker than those in the air; elsewhere what fell long ago
    vec3 albedo = petal ? mix(vec3(0.72, 0.44, 0.50), vec3(0.78, 0.62, 0.64), l.x)
                  : red ? (l.x < 0.4 ? vec3(0.36, 0.06, 0.02) : l.x < 0.75 ? vec3(0.42, 0.17, 0.04) : vec3(0.44, 0.34, 0.06))
                        : (l.x < 0.45 ? vec3(0.20, 0.13, 0.06) : l.x < 0.8 ? vec3(0.27, 0.23, 0.07) : vec3(0.12, 0.17, 0.05));
    outColor = albedo * (KEY_COLOR * lit * max(dot(n, KEY_DIR), 0.0) / PI + SKY_AMBIENT * 0.6);
    gl_Position = scene.viewProj * vec4(rel + (side * corner.x * 0.72 + along * corner.y) * size, 1.0);
}

void main() {
    const vec2 CORNERS[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));
    uint id = uint(gl_VertexIndex) / 6u;
    vec2 corner = CORNERS[gl_VertexIndex % 6];
    outCorner = corner;
    outColor = vec3(0.0);
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0); // culled unless one falls here
    if (gl_InstanceIndex == 1) {
        floatingLeaf(id, corner);
        return;
    }
    // nothing under water, in caves or high above the crowns
    if ((cameraFlags(scene) & (CAMERA_IN_ROCK | CAMERA_IN_WATER)) != 0u || scene.params.y > 4.0) return;
    vec3 cam = cameraWorld(scene);
    SurfaceSample column = surfaceAt(cam.xz);
    if (cam.y > column.height + 45.0) return;
    BiomeSample bs = biomeSample(column.height, 1.0, column.temperature, column.humidity, column.zone, column.water);
    float petals = share(bs, BIOME_CHERRY), leaves = share(bs, BIOME_AUTUMN) + share(bs, BIOME_GINKGO);
    vec3 h = hash3(id), g = hash3(id ^ 0x5bd1e995u);

    // with the wind ever more of them race by instead of falling: some of them at a time, their speed stays the same
    float gale = galeShare(stormLevel(scene));
    bool driven = fract(h.x * 57.0) < gale;
    float torn = driven ? 0.5 * mix(TREE_COVER[bs.primary], TREE_COVER[bs.secondary], bs.blend) : 0.0;
    if (g.x > petals + max(leaves * 0.6, torn)) return;
    bool petal = g.x <= petals;
    bool green = !petal && g.x > petals + leaves * 0.6;

    float t = scene.cameraFrac.w;
    float gust = windForce(cam.xz, t, gale);
    float speed = petal ? mix(0.5, 0.9, g.y) : mix(0.8, 1.5, g.y); // m/s downwards
    float swing = t * mix(1.1, 2.1, g.z) + h.x * 40.0;
    vec3 velocity = vec3(WIND_DIRECTION.x * 0.9, -speed, WIND_DIRECTION.y * 0.9);
    if (driven) {
        velocity = vec3(WIND_DIRECTION.x, 0.0, WIND_DIRECTION.y) * mix(7.0, 14.0, fract(h.y * 31.0)) +
                   vec3(2.0 * (h.z - 0.5), -speed * 1.6, 2.0 * (g.y - 0.5));
    }
    // the gust only leans on the path: multiplied with the time it would throw everything about when it changes
    vec3 sway = vec3(WIND_DIRECTION.x, 0.0, WIND_DIRECTION.y) * gust * 1.2 +
                vec3(sin(swing), 0.25 * cos(2.0 * swing), cos(swing * 0.83)) * (petal ? 0.25 : 0.45);
    vec3 path = velocity * t + sway;
    vec3 camChunkMod = mod(vec3(scene.cameraChunk.xyz) * 64.0, BOX);
    vec3 rel = mod(h * BOX + path - camChunkMod - scene.cameraFrac.xyz + BOX * 0.5, BOX) - BOX * 0.5;
    float d = length(rel);
    // opaque: they shrink instead of fading at the rim of the box and in front of the eye
    float size = (petal ? mix(0.008, 0.013, g.z) : mix(0.022, 0.04, g.z)) * smoothstep(BOX * 0.5, BOX * 0.4, d) * smoothstep(0.3, 0.8, d);
    if (size <= 0.0) return;

    // back along the straight way (without the sway, which would make it flicker) to the crown it fell from
    // metres
    float fall = driven ? 45.0 : 25.0;
    rayQueryEXT query;
    rayQueryInitializeEXT(query, tlas, gl_RayFlagsOpaqueEXT, 0xFF, rel - sway + scene.cameraFrac.xyz, 0.0, normalize(-velocity), fall);
    while (rayQueryProceedEXT(query)) {
    }
    if (rayQueryGetIntersectionTypeEXT(query, true) != gl_RayQueryCommittedIntersectionTriangleEXT ||
        uint(rayQueryGetIntersectionInstanceCustomIndexEXT(query, true)) < VEGETATION_INSTANCE_BIT) return;

    float turn = t * mix(1.5, 4.0, h.y) * (driven ? 3.0 : 1.0) + g.y * 40.0, heading = swing * 0.7 + g.z * 20.0;
    vec3 side = vec3(cos(heading), 0.0, sin(heading));
    vec3 along = normalize(vec3(-side.z * cos(turn), sin(turn), side.x * cos(turn)));
    vec3 n = cross(side, along);
    // never thinner than about a pixel: small ones would flicker
    vec4 centre = scene.viewProj * vec4(rel, 1.0);
    if (centre.w <= 0.1) return;
    size = max(size, 1.2 / 1440.0 * centre.w / abs(scene.viewProj[1][1]) * 2.0 * smoothstep(BOX * 0.5, BOX * 0.4, d));

    vec3 keyDir = KEY_DIR;
    rayQueryInitializeEXT(query, tlas, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT, 0xFF,
                          rel + scene.cameraFrac.xyz, 0.0, keyDir, 40000.0);
    while (rayQueryProceedEXT(query)) {
    }
    float lit = rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionNoneEXT ? 1.0 : 0.0;
    vec3 albedo = petal ? mix(vec3(0.80, 0.50, 0.56), vec3(0.85, 0.68, 0.70), h.z)
                        : h.z < 0.4 ? vec3(0.50, 0.09, 0.03) : h.z < 0.75 ? vec3(0.56, 0.24, 0.05) : vec3(0.58, 0.46, 0.08);
    if (green) albedo = h.z < 0.7 ? vec3(0.09, 0.17, 0.04) : vec3(0.20, 0.13, 0.07);
    // thin: about as bright on the side turned away from the sun
    outColor = albedo * (KEY_COLOR * lit * (0.25 + 0.75 * abs(dot(n, keyDir))) / PI + SKY_AMBIENT * 0.7);
    gl_Position = scene.viewProj * vec4(rel + (side * corner.x * 0.7 + along * corner.y) * size, 1.0);
}
