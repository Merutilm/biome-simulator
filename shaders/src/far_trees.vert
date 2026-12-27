#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.5 on 2026-12-24.
// Modified by Claude Opus 5.6 on 2026-12-27.
//
// Far tree impostors (they take the place of the real trees between 520 and 700 m, out to 5.4 km): camera-facing quads placed on
// world-anchored grids, no buffers. Band k covers [BAND_INNER * 2^k, BAND_INNER * 2^(k+1)) with cells of
// CELL0 * 2^k (constant on screen); one impostor per cell where the biome's tree density says so, standing for
// density * cell^2 trees (a single tree in band 0, a clump beyond). Neighbouring bands cross-fade by shrinking.
// Per vertex: cheap rejections first (band ring, frustum at two heights), then height / water / biome.

#include "scene_common.glsl"
#include "density.glsl"
#include "climate.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
#define SURFACE_BINDING 1
#include "surface_cache.glsl"

layout (location = 0) out vec3 outRelPos;
layout (location = 1) out vec2 outUV;       // x: -1 .. 1 across, y: 0 (ground) .. 1 (top)
layout (location = 2) flat out uvec4 outInfo; // x: form (0 broadleaf, 1 conifer, 2 wide canopy), y: hash, z: biome, w: clump trees
layout (location = 3) flat out vec3 outRight;
layout (location = 4) flat out vec3 outToCam;

const int BANDS = 3;              // GPCFarTrees::BANDS
const int SIDE = 272;             // GPCFarTrees::SIDE: cells per side of a band's square (2 * outer / cell)
const float BAND_INNER = 680.0;

// between these the impostors take the place of the trees one by one (also in VegetationLibrary.hpp)
const float IMPOSTORS_FROM = 520.0;
const float IMPOSTORS_ONLY = 700.0;
const float CELL0 = 10.0;

uint hashU(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

void cull() {
    gl_Position = vec4(0.0, 0.0, -2.0, 1.0); // outside the clip volume: the whole quad is dropped
    outRelPos = vec3(0.0);
    outUV = vec2(0.0);
    outInfo = uvec4(0u);
    outRight = vec3(0.0);
    outToCam = vec3(0.0);
}

bool outsideX(vec4 a, vec4 b) {
    return (a.x > a.w * 1.1 && b.x > b.w * 1.1) || (a.x < -a.w * 1.1 && b.x < -b.w * 1.1) || (a.w < 0.0 && b.w < 0.0);
}

void main() {
    int band = gl_InstanceIndex / (SIDE * SIDE);
    int local = gl_InstanceIndex % (SIDE * SIDE);
    float cell = CELL0 * float(1 << band);
    float inner = BAND_INNER * float(1 << band);
    float outer = inner * 2.0;
    vec3 cam = cameraWorld(scene);
    ivec2 camCell = ivec2(floor(cam.xz / cell));
    ivec2 coord = camCell + ivec2(local % SIDE, local / SIDE) - SIDE / 2;
    uint seed = uint(scene.cameraChunk.w);
    uint h = hashLattice(ivec3(coord.x, 31 + band, coord.y), seed + 130u);
    vec2 jitter = vec2(float(h & 1023u), float((h >> 10) & 1023u)) / 1023.0;
    vec2 xz = (vec2(coord) + 0.1 + 0.8 * jitter) * cell;
    vec2 d2 = xz - cam.xz;
    float dist = length(d2);
    float maxDistance = min(viewDistance(scene) * 1.2, BAND_INNER * 8.0);
    if (dist < (band == 0 ? IMPOSTORS_FROM : inner * 0.95) || dist > outer * 1.05 || dist > maxDistance) { cull(); return; }
    // horizontal frustum test at two heights (the terrain height is not known yet)
    vec4 lo = scene.viewProj * vec4(d2.x, -300.0 - cam.y, d2.y, 1.0);  // trees grow between ~0 and ~9 km
    vec4 hi = scene.viewProj * vec4(d2.x, 9500.0 - cam.y, d2.y, 1.0);
    if (outsideX(lo, hi)) { cull(); return; }

    SurfaceSample column = surfaceAt(xz);
    InlandWater water = column.water;
    float ground = column.height;
    if (ground < 0.8 || (water.kind != WATER_NONE && water.weight > 0.3 && ground < water.level + 0.6)) { cull(); return; }
    BiomeSample bs = biomeSample(ground, 0.9, column.temperature, column.humidity, column.zone, column.water);
    float density = mix(TREE_DENSITY[bs.primary], TREE_DENSITY[bs.secondary], bs.blend);
    float trees = density * cell * cell;
    if (float((h >> 20) & 1023u) / 1023.0 >= min(trees, 1.0) || column.mountain > 0.75) { cull(); return; }

    uint biome = bs.blend > 0.5 ? bs.secondary : bs.primary;
    float temperature = column.temperature - 0.0065 * max(ground, 0.0);

    // above the tree line, like the species near the camera
    if (temperature < -14.0) { cull(); return; }
    uint hs = hashU(h ^ 0x5bd1e995u);
    bool giant = biome == BIOME_REDWOOD;
    bool conifers = biome == BIOME_CONIFEROUS || biome == BIOME_TUNDRA || biome == BIOME_ALPINE || biome == BIOME_SNOWY_TAIGA ||
                    biome == BIOME_TEMPERATE_RAINFOREST || giant;
    bool leafy = biome == BIOME_BIRCH || biome == BIOME_GINKGO || biome == BIOME_MOSS_FOREST;
    bool wide = biome == BIOME_SAVANNA || biome == BIOME_RAINFOREST || biome == BIOME_BAOBAB || biome == BIOME_RED_SAVANNA;
    uint form = (conifers || (temperature < 6.0 && !leafy && (hs & 3u) != 0u)) ? 1u : wide && (hs & 1u) == 0u ? 2u : 0u;
    float clump = clamp(trees, 1.0, 24.0);
    float height = (form == 1u ? 20.0 : form == 2u ? 15.0 : 16.0) * (0.75 + 0.5 * float((hs >> 4) & 255u) / 255.0);
    if (biome == BIOME_TUNDRA || biome == BIOME_ALPINE || biome == BIOME_PEAT_BOG || biome == BIOME_MOSS_TUNDRA) height *= 0.45;
    if (biome == BIOME_MEDITERRANEAN || biome == BIOME_CACTUS_DESERT || biome == BIOME_MANGROVE) height *= 0.45;
    if (giant) height *= 2.6;
    float width = (form == 1u ? 0.32 : form == 2u ? 0.75 : 0.55) * height * sqrt(clump);

    // the clumps overlap
    if (band > 0) width *= 1.25;
    width = min(width, cell * 1.5);
    // band cross-fade: shrink towards both edges of the band (the neighbour grows over the same 10 %)
    float fade = smoothstep(inner * 0.95, inner * 1.05, dist) * (1.0 - smoothstep(outer * 0.95, outer * 1.05, dist));
    if (band == 0) {
        float lot = float(hashU(hs) & 1023u) / 1023.0;
        fade = clamp((smoothstep(IMPOSTORS_FROM, IMPOSTORS_ONLY, dist) * 1.1 - lot) * 10.0, 0.0, 1.0) * (1.0 - smoothstep(outer * 0.95, outer * 1.05, dist));
    }
    if (fade <= 0.01) { cull(); return; }

    const vec2 CORNERS[4] = vec2[](vec2(1, 0), vec2(1, 1), vec2(-1, 0), vec2(-1, 1)); // triangle strip
    vec2 c = CORNERS[gl_VertexIndex];
    vec3 base = vec3(xz.x, ground - 2.5, xz.y) - cam; // sunk: the base height ignores the small surface noise
    vec3 toCam = normalize(vec3(-base.x, 0.0, -base.z));
    vec3 right = normalize(cross(vec3(0.0, 1.0, 0.0), toCam));
    vec3 rel = base + right * c.x * width * 0.5 * fade + vec3(0.0, c.y * (height * fade + 2.5), 0.0);
    outRelPos = rel;
    outUV = c;
    outInfo = uvec4(form, hs, biome, uint(clump));
    outRight = right;
    outToCam = toCam;
    gl_Position = scene.viewProj * vec4(rel, 1.0);
}
