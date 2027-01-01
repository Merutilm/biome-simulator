#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
#extension GL_EXT_ray_query : require
//
// Created by Claude Opus 5.6 on 2026-12-27.
//
// One instance per place of FallingWater. Waterfall: a sheet of water that bends over the lip and falls on a parabola,
// then puffs of mist from the pool. Surf: puffs only, thrown up when a wave reaches the cliff.

#include "terrain_common.glsl"
#include "scene_common.glsl"
#include "density.glsl"
#include "water_waves.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
#define FALLING_BINDING 0
#include "falling_water.glsl"
layout (set = 0, binding = 1) uniform accelerationStructureEXT tlas;
#define SURFACE_BINDING 2
#include "clouds.glsl"

layout (location = 0) out vec3 outRelPos;
layout (location = 1) out vec4 outSheet;       // sheet: x: across (m), y: s since the lip, z: 0 lip .. 1 foot, w: how solid; puffs: xy: random, z: water level, w: alpha
layout (location = 2) out vec3 outLight;
layout (location = 3) flat out float outKind;  // 0 sheet, 1 mist, 2 drops, 3 clumps of snow

// sheet: x: how much water passes, y: m above the lip
layout (location = 4) out vec2 outCorner;

// sheet: 0 water .. 1 ice
layout (location = 5) out float outIce;

// against the flow of the river above it, unit length
layout (location = 6) flat out vec2 outInto;

// 0 .. 1, how brown a flood has turned the river: floodAt
layout (location = 7) flat out float outMud;

// GPCFallingWater
const int ACROSS = 48;
const int DOWN = 28;
const int MIST = 72;

// the ones from MIST on are clouds of drops
const int PUFFS = 480;

float hash1(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return float(x >> 8) / 16777216.0;
}

/** Light on what flies at rel: the sun or the moon unless something stands before it, and scattered times the light of the sky. */
vec3 airLight(vec3 rel, vec3 scattered) {
    vec3 keyDir = KEY_DIR;
    float lit = 0.0;
    if (KEY_ON) {
        rayQueryEXT query;
        rayQueryInitializeEXT(query, tlas, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT, 0xFF,
                              rel + scene.cameraFrac.xyz, 0.1, keyDir, 3000.0);
        while (rayQueryProceedEXT(query)) {
        }
        bool open = rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionNoneEXT;
        lit = open ? distantShadow(rel + cameraWorld(scene), keyDir) : 0.0;
    }

    // it mixes the light of the sky and of the ground
    vec3 ambient = SKY_AMBIENT;
    ambient = scattered * mix(ambient, vec3(dot(ambient, vec3(0.2126, 0.7152, 0.0722))), 0.8);
    return KEY_COLOR * 0.45 * lit + ambient;
}

vec3 waterLight(vec3 rel) { return airLight(rel, vec3(2.0 + 1.5 * SKY_LIGHT.overcast)); }

/**
 * Snow that a bough has let go: clumps that fall straight, the powder that they leave behind and that drifts away, and what they
 * throw up on the ground.
 */
void snowPuff(int id, FallingPlace place, vec2 corner) {
    const int CLUMPS = 14;
    const int POWDER = 50;
    float age = place.direction.w - 2.0, below = -place.direction.z;
    uint h = uint(id) * 0x9E3779B9u ^ floatBitsToUint(place.direction.x) ^ floatBitsToUint(place.direction.z);
    float a = hash1(h), b = hash1(h ^ 0x68E31DA4u), c = hash1(h ^ 0xB5297A4Du), e = hash1(h ^ 0x1B56C4E9u);
    vec2 around = (0.4 + 1.8 * sqrt(e)) * place.lip.w * vec2(cos(6.2832 * a), sin(6.2832 * a));
    vec3 offset;
    float radius, alpha;
    bool clump = id < CLUMPS;
    if (clump) {
        // one after the other
        float since = age - 0.35 * b * b;
        if (since < 0.0) return;
        offset = vec3(around.x, -4.4 * since * since, around.y);
        if (offset.y < -below) return;
        radius = 0.05 + 0.11 * c * c;
        alpha = 0.95;
    } else if (id < POWDER) {
        // torn off the clumps on their way: the air stops it at once
        float way = below * b, since = age - sqrt(way / 4.4) - 0.2 * c;
        if (since < 0.0) return;
        float life = since / (2.2 + 3.0 * c);
        if (life > 1.0) return;
        offset = vec3(around.x, -way, around.y) * vec3(1.0 + 1.6 * since, 1.0, 1.0 + 1.6 * since);
        offset.y -= (0.35 + 0.5 * a) * since;
        offset.xz += place.direction.xy * since * smoothstep(0.0, 1.2, since);
        if (offset.y < -below) return;
        radius = 0.10 + 0.40 * sqrt(life);
        alpha = 0.42 * (1.0 - life) * (1.0 - life) * smoothstep(0.0, 0.1, since);
    } else {
        // from the ground
        float since = age - sqrt(below / 4.4) - 0.1 * b, life = since / (0.9 + 0.8 * c);
        if (life < 0.0 || life > 1.0) return;
        float out1 = 1.1 * (1.0 - exp(-3.0 * since));
        offset = vec3(around.x, -below, around.y) + vec3(cos(6.2832 * a), 0.0, sin(6.2832 * a)) * out1;
        offset.y += 0.05 + (0.5 + 0.5 * c) * out1 - 0.3 * since * since;
        offset.xz += place.direction.xy * 0.5 * since;
        radius = 0.18 + 0.45 * sqrt(life);
        alpha = 0.30 * (1.0 - life);
    }
    vec3 rel = place.lip.xyz + offset;
    alpha *= smoothstep(0.5, 2.0, length(rel));
    if (alpha <= 0.002) return;
    vec3 right = normalize(vec3(scene.viewProj[0][0], scene.viewProj[1][0], scene.viewProj[2][0]));
    vec3 up = normalize(vec3(scene.viewProj[0][1], scene.viewProj[1][1], scene.viewProj[2][1]));

    // the edge of a shadow goes through the puffs. Between the crowns less of the blue sky, as on the snow below
    vec3 toCorner = (right * corner.x + up * corner.y) * radius;
    outLight = sceneFog(airLight(rel + 0.6 * toCorner, vec3(1.0, 1.0, 0.88)) * vec3(0.96, 0.98, 1.0), rel, scene);
    rel += toCorner;
    outRelPos = rel;
    outKind = clump ? 3.0 : 1.0;
    outCorner = corner;

    // no water below that would end it
    outSheet = vec4(a * 40.0, b * 40.0, rel.y - 10.0, alpha);
    gl_Position = scene.viewProj * vec4(rel, 1.0);
}

void puff(int id, FallingPlace place, vec2 corner) {
    float t = scene.cameraFrac.w;
    float sea = seaState(gl_InstanceIndex / FALLING_STRIDE);
    uint h = uint(id) * 0x9E3779B9u ^ floatBitsToUint(place.lip.x);
    vec2 into = place.direction.xy, side = vec2(-into.y, into.x);
    float a = hash1(h), b = hash1(h ^ 0x68E31DA4u), c = hash1(h ^ 0xB5297A4Du), e = hash1(h ^ 0x1B56C4E9u);
    float across = (2.0 * a - 1.0) * place.lip.w;
    vec3 world;
    float radius, alpha;

    // height of the water below, the mist ends there without an edge
    float surface = place.direction.z;
    bool drops = id >= MIST;

    // a thin stream throws up little: the mist would hide it
    float wide = smoothstep(1.0, 8.0, place.lip.w);
    if (place.direction.w > 0.5) {
        // surf: the wave hits, the water flies up in fans and falls back
        vec2 xz = place.lip.xz + side * across;
        float depth = max(-place.direction.z, 0.0);
        float waves = shoreWaves(shoreShift(xz).z, depth, seaClock(gl_InstanceIndex / FALLING_STRIDE), sea), number = mod(floor(waves), SHORE_WAVES);
        float since = fract(waves) * shorePeriod(sea) - 0.55 * b;
        float fan = 0.6 + 0.65 * smoothstep(-0.25, 0.35, gradientNoise(vec3(xz / 9.0, 0.618 * number), 110u));
        float speed = (4.0 + 9.0 * c) * fan * sqrt(shoreSwell(xz, t, 0.0)) * (1.0 + 1.1 * sea);
        float flight = 2.0 * speed / 9.81;
        float life = since / flight;
        if (life < 0.0 || life > 1.0) return;
        float base = 0.12 * min(0.8 * depth, 1.0 + 6.0 * sea);
        surface = 0.0;
        world = vec3(xz.x, base + speed * since - 4.905 * since * since, xz.y);
        world.xz -= into * (0.8 + (0.8 + 3.5 * e * e) * since) - side * (e - 0.5) * 7.0 * since;
        radius = (drops ? mix(0.5, 1.6, life) : mix(1.2, 4.2, life)) * (1.0 + 0.8 * sea);
        alpha = (drops ? 0.95 : 0.5) * (1.0 - life * life) * smoothstep(0.0, 0.05, life);
    } else if (drops) {
        // the falling water throws up drops from the pool
        float drop = place.lip.y - place.direction.z;
        if (e < 1.4 * frozenShare(place)) return;
        float speed = sqrt(drop) * (0.7 + 1.1 * c);
        float flight = 2.0 * speed / 9.81;
        float life = fract(t / flight + b);
        float since = life * flight;
        vec2 xz = place.lip.xz + side * across - into * (fallingReach(drop) + (e * 1.1 - 0.15) * 0.35 * sqrt(drop) * (1.0 + 2.0 * since));
        world = vec3(xz.x, place.direction.z + speed * since - 4.905 * since * since, xz.y);
        radius = mix(0.5, 1.5, life) * (0.6 + 0.012 * drop) * mix(0.5, 1.0, wide);
        alpha = 0.9 * (1.0 - life * life) * mix(0.35, 1.0, wide);
    } else {
        // mist: rises from the pool and drifts away
        float drop = place.lip.y - place.direction.z;
        float duration = 5.0 + 4.0 * b;
        float life = fract(t / duration + c);
        vec2 xz = place.lip.xz + side * across - into * (fallingReach(drop) + (0.3 + 0.7 * a) * (2.0 + 0.6 * drop) * life);
        world = vec3(xz.x, place.direction.z + 0.6 + (0.15 + 0.4 * b) * drop * life, xz.y);
        radius = mix(2.0, 4.0 + 0.26 * drop, life) * mix(0.45, 1.0, wide);
        alpha = 0.34 * (1.0 - frozenShare(place)) * sin(3.14159 * life) * (1.0 - 0.5 * life) * mix(0.3, 1.0, wide);
    }
    vec3 rel = world - cameraWorld(scene);
    float distance = length(rel);

    // no wall of fog right in front of the camera
    alpha *= smoothstep(1.0, 9.0, distance);
    if (alpha <= 0.002) return;
    vec3 right = normalize(vec3(scene.viewProj[0][0], scene.viewProj[1][0], scene.viewProj[2][0]));
    vec3 up = normalize(vec3(scene.viewProj[0][1], scene.viewProj[1][1], scene.viewProj[2][1]));

    // the side toward the sun or the moon is brighter
    vec3 keyDir = KEY_DIR;
    float facing = KEY_ON && !drops ? dot(corner, vec2(dot(right, keyDir), dot(up, keyDir))) : 0.0;

    // the spray of muddy water, not the surf
    float mud = place.direction.w > 0.5 ? 0.0 : floodAt(place.lip.xz).w;
    vec3 tint = mix(vec3(1.0), vec3(0.86, 0.79, 0.66), (drops ? 0.8 : 0.4) * mud);
    outLight = sceneFog(waterLight(rel + vec3(0.0, 0.5, 0.0)) * tint * (0.9 + 0.25 * facing), rel, scene);
    rel += (right * corner.x + up * corner.y) * radius;
    outRelPos = rel;
    outKind = drops ? 2.0 : 1.0;
    outCorner = corner;
    outSheet = vec4(a * 40.0, b * 40.0, surface - cameraWorld(scene).y, alpha);
    gl_Position = scene.viewProj * vec4(rel, 1.0);
}

void main() {
    const vec2 CORNERS[6] = vec2[](vec2(0, 0), vec2(1, 0), vec2(1, 1), vec2(0, 0), vec2(1, 1), vec2(0, 1));
    outRelPos = vec3(0.0);
    outSheet = vec4(0.0);
    outLight = vec3(0.0);
    outKind = 0.0;
    outCorner = vec2(0.0);
    outIce = 0.0;
    outInto = vec2(0.0);
    outMud = 0.0;
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0); // culled unless drawn
    if ((cameraFlags(scene) & CAMERA_IN_ROCK) != 0u) return;
    FallingPlace place = fallingPlaces[gl_InstanceIndex];
    vec2 corner = CORNERS[gl_VertexIndex % 6];
    int quad = gl_VertexIndex / 6;
    if (quad >= ACROSS * DOWN) {
        if (place.direction.w >= 2.0) snowPuff(quad - ACROSS * DOWN, place, corner * 2.0 - 1.0);
        else puff(quad - ACROSS * DOWN, place, corner * 2.0 - 1.0);
        return;
    }
    if (place.direction.w > 0.5) return;
    outMud = floodAt(place.lip.xz).w;
    vec2 grid = (vec2(quad % ACROSS, quad / ACROSS) + corner) / vec2(ACROSS, DOWN);
    float drop = place.lip.y - place.direction.z;
    float reach = fallingReach(drop);
    float across = (2.0 * grid.x - 1.0) * (place.lip.w + 1.5);

    // the first rows lie on the river above the lip
    const float APRON = 0.2;

    // as far as the surface of the river leaves off before the lip: its cells grow with the distance (water.vert)
    vec2 away = abs(place.lip.xz - cameraWorld(scene).xz);
    float apron = max(16.0, 3.0 * inlandCellAt(max(away.x, away.y)) + 6.0);
    float w = max(grid.y - APRON, 0.0) / (1.0 - APRON);
    float along = grid.y < APRON ? apron * (1.0 - grid.y / APRON) : -reach * w;
    float t = scene.cameraFrac.w;
    vec2 into = place.direction.xy;

    // how much of the river passes here: strong streams, thin veils, and rock that stays dry
    vec2 beside = place.lip.xz + vec2(-into.y, into.x) * across;
    float flow = 0.75 + 1.5 * gradientNoise(vec3(beside / 9.0, 0.5), 100u) + 0.8 * gradientNoise(vec3(beside / 2.7, 1.5), 101u);
    flow *= smoothstep(0.0, 4.0, place.lip.w + 1.5 - abs(across));

    // the thin veils and the edges freeze first, the strongest stream last; the river above it: water.frag
    float frost = frozenShare(place);
    float ice = smoothstep(0.0, 0.35, 1.7 * frost - clamp(flow, 0.0, 1.3)) * smoothstep(0.0, 0.05, frost);
    along += 1.1 * w * (1.0 - ice) * gradientNoise(vec3(across * 0.35, w * 2.0 - t * 0.5, 0.5), 93u);

    // columns that have grown out from the rock, on a foot of ice
    if (ice > 0.0) along = mix(along, 0.75 * along - w * (0.8 + 2.2 * w * w * w + 2.4 * max(gradientNoise(vec3(beside * 0.5, 1.5 * w), 119u), -0.2)), step(0.001, w) * ice);

    // the lip lies where lipShift moved it in the terrain
    vec2 across2 = vec2(-into.y, into.x) * across;
    vec2 lip = place.lip.xz + across2;
    for (int i = 0; i < 2; ++i) lip = place.lip.xz + across2 - into * lipShift(lip, worldSeed(scene));
    vec2 xz = lip + into * along;
    vec3 rel = vec3(xz.x, place.lip.y + 0.04 - (drop + 0.4) * w * w, xz.y) - cameraWorld(scene);
    outRelPos = rel;
    outIce = ice;
    outInto = into;
    outCorner = vec2(clamp(flow, 0.0, 1.0), max(along, 0.0));
    outSheet = vec4(across, w * sqrt(2.0 * drop / 9.81), w, 1.0 - smoothstep(0.56 * apron, apron, along));
    outLight = waterLight(rel - vec3(into.x, 0.0, into.y) * 1.5);
    gl_Position = scene.viewProj * vec4(rel, 1.0);
}
