#version 460
#extension GL_GOOGLE_include_directive : require
//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// Grass: instanced indirect draw of the tufts the cull pass kept (gl_InstanceIndex -> visible list -> tuft).
// 45 vertices per tuft (15 triangles), unit height, scaled per tuft. Far tufts (thinned by the cull pass) are widened
// so the coverage stays; tufts shrink to nothing at the grass radius. Wind: travelling gusts, tips only.

#include "terrain_common.glsl"
#include "scene_common.glsl"
#include "vegetation_common.glsl"
#include "wind.glsl"
#include "flowers.glsl"
#include "grass_tuft.glsl"

layout (push_constant) uniform Push { ScenePush scene; };

layout (std430, set = 0, binding = 0) readonly buffer Vertices { VegetationVertex vertices[]; };
layout (std430, set = 0, binding = 1) readonly buffer Tufts { Tuft tufts[]; };
layout (std430, set = 0, binding = 3) readonly buffer SlotChunks { ivec4 slotChunks[]; };
layout (std430, set = 0, binding = 4) readonly buffer Visible { uint visible[]; };

layout (location = 0) out vec3 outRelPos;
layout (location = 1) out vec3 outNormal;
layout (location = 2) out vec3 outAlbedo;
layout (location = 3) flat out uint outMaterial;
layout (location = 4) out float outHeight;
layout (location = 5) out vec2 outUv;
layout (location = 6) flat out uint outKind; // vegetation.frag: bits 0-1 leaf card (3 none), 2 rock, 3 grass, 5 fern, 9-11 FLOWER_*, 12-15 seed of the flower
layout (location = 7) out vec3 outRestPos; // before the wind (steady shadow rays)

const uint VERTICES_PER_TUFT = 45u; // GRASS_TUFT_TRIANGLES * 3
const uint TUFTS_PER_SLOT = 174592u; // GrassSystem::SLOT_CAPACITY
const float GRASS_RADIUS = 150.0;   // GrassSystem::RADIUS
const uint GRASS_SEA = 11u;         // climate.glsl

// the vertices of the flowers of a tuft follow those of its three stems (generateGrassTuft)
const uint FIRST_FLOWER_VERTEX = 27u;

layout (location = 8) out vec2 outFlow; // MF_FLOW

invariant gl_Position; // the depth pass and the shading pass must agree exactly

/** FLOWER_* of a tuft. */
uint flowerOf(uint variant) {
    return variant >= 8u && variant <= 10u ? FLOWER_BUTTERCUP + variant - 8u : variant >= 12u && variant <= 14u ? FLOWER_LAVENDER + variant - 12u : FLOWER_NONE;
}

/** uv of a vertex of a flower (flowers.glsl); k: its number from FIRST_FLOWER_VERTEX on. */
vec2 flowerUv(uint flower, uint k) {
    if (flower > FLOWER_CRANESBILL) return k % 3u == 0u ? vec2(-1.0, 0.0) : k % 3u == 1u ? vec2(1.0, 0.0) : vec2(0.0, 1.0);

    // corners 0 1 2, 0 2 3 of a square
    uint corner = k % 6u < 3u ? k % 6u : k % 6u == 3u ? 0u : k % 6u - 2u;
    return vec2(corner == 1u || corner == 2u ? 1.0 : -1.0, corner >= 2u ? 1.0 : -1.0);
}

/** Where the wind (or the swell) moves a point of a tuft, by itself. up: 0 root .. 1 tip, across: place on the blade, gust: windForce. */
vec3 tuftSway(vec2 worldXZ, float up, float across, float height, bool seagrass, float gust, float time) {

    if (seagrass) { // the swell moves it slowly to and fro
        return windLean(up * height, up * up * height * (0.25 + 0.45 * sin(time * 0.9 + dot(worldXZ, vec2(0.23, 0.31))) +
                                                         0.10 * sin(time * 2.1 + dot(worldXZ, vec2(1.9, 1.3)))));
    }
    float gale = galeShare(stormLevel(scene));
    float flutter = sin(time * 4.7 + dot(worldXZ, vec2(1.3, 0.7))) * 0.25;
    if (gale > 0.0) flutter += gale * sin(time * 12.7 + dot(worldXZ, vec2(3.1, 2.3)) + across * 9.0) * 0.8;
    return windLean(up * height, up * up * height * 0.35 * (gust + flutter));
}

void main() {
    uint index = visible[gl_InstanceIndex];
    Tuft t = tufts[index];
    uint slot = index / TUFTS_PER_SLOT;
    uint variant = tuftVariant(t);
    VegetationVertex v = vertices[tuftMesh(t) * VERTICES_PER_TUFT + uint(gl_VertexIndex)];

    vec3 root = vec3(slotChunks[slot].xyz - scene.cameraChunk.xyz) * CHUNK_SIZE0 - scene.cameraFrac.xyz + tuftLocal(t);
    float d = length(root);
    float keep = tuftKeep(variant, d);
    float widen = min(2.6, inversesqrt(max(keep, 0.02)));
    float height = float((t.packed >> 8) & 255u) / 255.0 * 2.0;
    height *= (1.0 + 0.25 * (1.0 - keep)) * (1.0 - smoothstep(GRASS_RADIUS - 30.0, GRASS_RADIUS, d));
    mat3 rotation = yawRotation(float(t.packed & 255u) / 255.0 * 6.2831853);
    vec3 local = rotation * vec3(v.position.x * height * widen, v.position.y * height, v.position.z * height * widen);

    outRestPos = root + local;

    float time = scene.cameraFrac.w;
    vec2 worldXZ = root.xz + scene.cameraFrac.xz + vec2(scene.cameraChunk.xz) * CHUNK_SIZE0;
    bool seagrass = variant == GRASS_SEA;
    float gale = galeShare(stormLevel(scene));
    vec2 gusts = seagrass ? vec2(0.0) : vec2(windForce(worldXZ, time, gale), windForce(worldXZ, time - FLOW_STEP, gale));
    vec3 now = tuftSway(worldXZ, v.position.y, v.position.x, height, seagrass, gusts.x, time);
    vec3 before = tuftSway(worldXZ, v.position.y, v.position.x, height, seagrass, gusts.y, time - FLOW_STEP);

    // [water] weed: now, before

    // [ground] pieces: local, now, before

    local += now;
    outFlow = windFlow(scene.viewProj, outRestPos + before, root + local);

    vec3 rel = root + local;
    outRelPos = rel;
    outNormal = rotation * unpackVegetationNormal(v.packed);
    float tint = 0.85 + 0.3 * float((t.packed >> 20) & 15u) / 15.0;
    vec3 albedo = unpackVegetationAlbedo(v.packed);
    if ((v.packed >> 30) == 1u) albedo.b = albedo.g * 0.62; // leaf material: blue bits hold card data
    // fresh and dry tufts side by side, in patches
    float dry = fract(float((t.packed >> 20) & 15u) * 0.618 + float(t.packed & 255u) * 0.137);
    dry = dry * dry * (0.5 + 0.5 * sin(worldXZ.x * 0.21 + 2.0 * sin(worldXZ.y * 0.17)));
    uint flower = (v.packed >> 30) == 3u ? flowerOf(variant) : FLOWER_NONE;
    outAlbedo = albedo * sqrt(flower != FLOWER_NONE ? vec3(tint) : tint * mix(vec3(1.0), vec3(1.7, 1.05, 0.9), 0.6 * dry));
    outMaterial = v.packed >> 30;
    uint card = (v.packed >> 26) & 15u; // generateGrassTuft: place of the vertex on its blade
    bool blade = (v.packed >> 30) == 1u;
    bool tip = (card & 4u) != 0u;
    outUv = flower != FLOWER_NONE ? flowerUv(flower, uint(gl_VertexIndex) - FIRST_FLOWER_VERTEX) : !blade ? vec2(0.0) : tip ? vec2(0.0, 1.0) : vec2((card & 1u) != 0u ? 1.0 : -1.0, (card & 2u) != 0u ? 0.55 : 0.0);
    outKind = 3u | 8u | (blade && (card & 8u) != 0u ? 32u : 0u) | flower << 9 | (flower != FLOWER_NONE ? ((t.packed >> 20) & 15u) << 12 : 0u);
    outHeight = v.position.y * 12.0; // vegetation.frag canopy term: dark at the root, full at the tip

    // [ground] pieces: outNormal, outAlbedo, outUv, outKind, outHeight

    // [water] weed: outKind

    // [grass] outKind bits 16-31

    gl_Position = scene.viewProj * vec4(rel, 1.0);
}
