#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
#extension GL_EXT_ray_query : require
//
// Created by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// Petals of the cherry groves and leaves of the autumn forests on their way down: world-anchored points wrapped into a
// box around the camera like the motes of particles.vert, but opaque. Each one tumbles, swings and drifts with the gusts.
// A gale tears green leaves and twigs from the trees of all the other forests, too, and drives them along.
// One is there only if the way it has come leads back to a tree: none above the crowns or in the open.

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

void main() {
    const vec2 CORNERS[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));
    uint id = uint(gl_VertexIndex) / 6u;
    vec2 corner = CORNERS[gl_VertexIndex % 6];
    outCorner = corner;
    outColor = vec3(0.0);
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0); // culled unless one falls here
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
