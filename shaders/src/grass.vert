#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// Grass: instanced indirect draw of the tufts the cull pass kept (gl_InstanceIndex -> visible list -> tuft).
// 45 vertices per tuft (15 triangles), unit height, scaled per tuft. Far tufts (thinned by the cull pass) are widened
// so the coverage stays; tufts shrink to nothing at the grass radius. Wind: travelling gusts, tips only.
// What changes per frame comes from the cull pass (SeenTuft), the same for the depth pass and the shading pass.

#include "terrain_common.glsl"
#include "scene_common.glsl"
#include "vegetation_common.glsl"
#include "wind.glsl"
#include "flowers.glsl"
#include "grass_tuft.glsl"
#include "trodden.glsl"
#include "biome_table.glsl"
#include "ground_pieces.glsl"

layout (push_constant) uniform Push { ScenePush scene; };

layout (std430, set = 0, binding = 0) readonly buffer Vertices { VegetationVertex vertices[]; };
layout (std430, set = 0, binding = 1) readonly buffer Tufts { Tuft tufts[]; };
layout (std430, set = 0, binding = 3) readonly buffer SlotChunks { ivec4 slotChunks[]; };
layout (std430, set = 0, binding = 4) readonly buffer Visible { uint visible[]; };

#define SHADE_BINDING 11
#include "mammal_shades.glsl"

layout (location = 0) out vec3 outRelPos;
layout (location = 1) out vec3 outNormal;
layout (location = 2) out vec3 outAlbedo;
layout (location = 3) flat out uint outMaterial;
layout (location = 4) out float outHeight;
layout (location = 5) out vec2 outUv;
layout (location = 6) flat out uint outKind; // vegetation.frag: bits 0-1 leaf card (3 none), 2 rock, 3 grass, 4 and 6-8 shadow of an animal, 5 fern, 9-11 FLOWER_*, 12-15 seed of the flower, 16-23 dew (pieces on the ground: snow), 24-31 frost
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

    if (seagrass) {
        // the swell runs over the meadow and moves it to and fro, in sets of strong and weak ones; the tips follow later
        float set = 0.55 + 0.45 * sin(time * 0.19 + dot(worldXZ, vec2(0.017, -0.011)) + 1.5 * sin(worldXZ.y * 0.021));
        float swell = time * 0.95 - dot(worldXZ, vec2(0.17, 0.13)) - 1.3 * up;
        float own = sin(time * 2.1 + dot(worldXZ, vec2(1.9, 1.3)) - 2.4 * up);
        return windLean(up * height, pow(up, 1.6) * height * (0.18 + set * (0.62 * sin(swell) + 0.16 * sin(2.0 * swell + 0.7)) + 0.10 * own));
    }
    float gale = galeShare(stormLevel(scene));
    float flutter = sin(time * 4.7 + dot(worldXZ, vec2(1.3, 0.7))) * 0.25;
    if (gale > 0.0) flutter += gale * sin(time * 12.7 + dot(worldXZ, vec2(3.1, 2.3)) + across * 9.0) * 0.8;
    return windLean(up * height, up * up * height * 0.35 * (gust + flutter));
}

/** Waves that run along a weed. x: along the current, y: across it; beat: rad */
vec2 weedWave(float beat, float up) {
    return vec2(sin(beat - 3.6 * up) + 0.4 * sin(1.7 * beat - 6.0 * up + 1.0), sin(0.83 * beat - 4.2 * up + 2.0));
}

/**
 * Weed in a river: pressed down by the water that runs over it, waves run along it to its tips. up, height: as tuftSway,
 * along: horizontal, down the river, speed: 0 .. 1
 */
vec3 weedSway(vec2 worldXZ, float up, float height, vec2 along, float speed, float time) {
    // two beats for all of them, a slow and a quick one: with a beat of its own for every speed neighbours drift apart for ever
    float at = dot(worldXZ, vec2(1.7, 2.3));
    vec2 wave = mix(weedWave(0.7 * time + at, up), weedWave(2.6 * time + at, up), speed);

    // most of it at the root: a blade has only one or two joints
    float bend = (0.7 + 0.3 * up) * (0.10 + 1.15 * smoothstep(0.0, 0.7, speed)) + 0.10 * up * wave.x;
    vec2 across = vec2(-along.y, along.x) * up * height * mix(0.05, 0.09, speed) * wave.y;
    return vec3(along * sin(bend) * up * height + across, (cos(bend) - 1.0) * up * height).xzy;
}

void main() {
    uint first = 3u * uint(gl_InstanceIndex);
    SeenTuft seen = unpackSeenTuft(uvec3(visible[first], visible[first + 1u], visible[first + 2u]));
    Tuft t = tufts[seen.index];
    uint slot = seen.index / TUFTS_PER_SLOT;
    uint variant = tuftVariant(t);
    VegetationVertex v = vertices[tuftMesh(t) * VERTICES_PER_TUFT + uint(gl_VertexIndex)];

    vec3 root = vec3(slotChunks[slot].xyz - scene.cameraChunk.xyz) * CHUNK_SIZE0 - scene.cameraFrac.xyz + tuftLocal(t);
    float d = length(root);
    float keep = tuftKeep(t, d);
    float widen = min(2.6, inversesqrt(max(keep, 0.02)));
    float height = float((t.packed >> 8) & 255u) / 255.0 * 2.0;
    height *= (1.0 + 0.25 * (1.0 - keep)) * (1.0 - smoothstep(GRASS_RADIUS - 30.0, GRASS_RADIUS, d));
    mat3 rotation = yawRotation(float(t.packed & 255u) / 255.0 * 6.2831853);
    vec3 local = rotation * vec3(v.position.x * height * widen, v.position.y * height, v.position.z * height * widen);

    // m, where the tuft stands or lies, and FLOW_STEP ago
    vec3 upright = local, earlier = local;
    if (seen.lying > 0.0) {
        // three vertices of a triangle, three triangles of a blade; behind them the flowers of the stems
        uint k = uint(gl_VertexIndex), stem = k < FIRST_FLOWER_VERTEX || (v.packed >> 30) == 1u ? k / 9u : (k - FIRST_FLOWER_VERTEX) / 6u;
        vec3 end = vertices[tuftMesh(t) * VERTICES_PER_TUFT + stem * 9u + 8u].position;
        vec3 tip = rotation * vec3(end.x * widen, end.y, end.z * widen) * height;
        float dice = fract(float(t.packed & 255u) * 0.317 + float(stem) * 0.618);

        // matted: every blade has given way in its own direction
        float astray = (fract(dice * 7.13) - 0.5) * 1.1, c = cos(astray), s = sin(astray);
        vec2 way = vec2(c * seen.way.x + s * seen.way.y, c * seen.way.y - s * seen.way.x);
        local = layDown(upright, tip, v.position.y, height, way, seen.lying, dice, tuftRise(t));
        earlier = seen.change > 0.0 ? layDown(upright, tip, v.position.y, height, way, seen.lying - seen.change, dice, tuftRise(t)) : local;
    }
    outRestPos = root + local;

    float time = scene.cameraFrac.w;
    vec2 worldXZ = root.xz + scene.cameraFrac.xz + vec2(scene.cameraChunk.xz) * CHUNK_SIZE0;
    bool seagrass = variant == GRASS_SEA;
    vec2 gusts = seen.gust;
    vec3 now = tuftSway(worldXZ, v.position.y, v.position.x, height, seagrass, gusts.x, time);
    vec3 before = tuftSway(worldXZ, v.position.y, v.position.x, height, seagrass, gusts.y, time - FLOW_STEP);

    bool weed = variant == GRASS_SPECIAL && tuftTint(t) == KIND_WEED;
    if (weed) {
        vec2 along = (rotation * vec3(0.0, 0.0, 1.0)).xz;
        float speed = float((t.ground >> 16) & 255u) / 255.0;
        now = weedSway(worldXZ, v.position.y, height, along, speed, time);
        before = weedSway(worldXZ, v.position.y, height, along, speed, time - FLOW_STEP);
    }

    // pieces lie on the ground, whose slope they follow: no wind; the last ones shrink
    bool piece = tuftPiece(t);
    vec2 rise = tuftRise(t);
    if (piece) {
        height *= 1.0 - smoothstep(PIECES_RADIUS - 3.5, PIECES_RADIUS, d);
        local = rotation * (v.position * height);

        // 0.02: how far grass_generate.comp has sunk them along the normal
        local.y += dot(rise, local.xz) + 0.02 * length(vec3(rise, 1.0));
        outRestPos = root + local;
        earlier = local;
        now = vec3(0.0);
        before = vec3(0.0);
    }

    // no wind among what lies on the ground
    float standing = 1.0 - 0.85 * seen.lying;
    local += now * standing;
    outFlow = windFlow(scene.viewProj, root + earlier + before * standing, root + local);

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

    if (piece) {
        uint kind = tuftTint(t), biome = (t.ground >> 26) & 63u, lot = (t.packed ^ t.place) * 0x9E3779B1u;
        outNormal = normalize(outNormal - vec3(rise.x, 0.0, rise.y) * outNormal.y);

        // every leaf of a cluster has a colour of its own: its brightness in the mesh is the number
        vec3 own = unpackVegetationAlbedo(v.packed);
        float shade = fract(float(lot >> 16) / 65536.0 + (blade ? 7.31 * float(uint(gl_VertexIndex) / 12u) : 0.0));
        outAlbedo = sqrt(pieceColor(kind, biome, blade, own * own, shade) * (0.8 + 0.4 * float((lot >> 8) & 255u) / 255.0));

        // corners of a leaf: base, side, tip, side, middle
        uint corner = card & 7u;
        outUv = !blade ? vec2(0.0) : vec2(corner == 1u ? 1.0 : corner == 3u ? -1.0 : 0.0, (corner == 0u ? 0.0 : corner == 2u ? 1.0 : 0.5) + 4.0 * floor(shade * 15.99));
        outKind = 3u | 8u | (blade ? pieceOutline(kind, biome, (t.ground >> 24) & 3u) : OUTLINE_SOLID) << 12;
        if ((kind >= PIECE_PEBBLES && kind <= PIECE_SNAILS) || kind == PIECE_CONES || kind == PIECE_BARK) outKind |= 4u;

        // as open to the sky as the lower half of the grass
        outHeight = 4.0 + 40.0 * v.position.y;
    }

    if (weed) outKind |= 15u << 12;

    // bits 16-23 dew, 24-31 frost
    if (!seen.silted) outKind |= seen.rime << 16;

    // lying blades show their flat side to the sky and to where they were pushed from
    if (seen.lying > 0.0) {
        vec2 rise = tuftRise(t);
        vec3 ground = normalize(vec3(-rise.x, 1.0, -rise.y));
        outNormal = mix(outNormal, normalize(ground + 0.35 * vec3(seen.way.x, 0.0, seen.way.y) + 0.25 * (outNormal - vec3(0.0, 1.0, 0.0))), seen.lying);

        // nothing above shades them, and they show their paler undersides
        outHeight = mix(outHeight, max(outHeight, 6.5), seen.lying);
        if (blade) outAlbedo *= mix(vec3(1.0), vec3(1.32, 1.24, 1.40), seen.lying);
    }

    // mud as far up as the flood stood
    if (seen.silted) {
        float top = float(seen.rime & 255u) / 255.0;
        outAlbedo = mix(outAlbedo, sqrt(vec3(0.062, 0.054, 0.040)), 0.8 * (1.0 - smoothstep(top - 0.25, top + 0.05, v.position.y)) * smoothstep(0.0, 0.2, top));
    }

    // once for a triangle, they are so small
    if (seen.shaded) {
        float near;
        uint shade = uint(15.5 - 15.0 * mammalShadow(scene.cameraChunk.xyz, outRestPos + scene.cameraFrac.xyz, KEY_DIR, near));
        outKind |= (shade & 1u) << 4 | (shade & 14u) << 5;
    }

    gl_Position = scene.viewProj * vec4(rel, 1.0);
}
