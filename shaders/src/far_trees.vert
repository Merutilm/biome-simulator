#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.5 on 2026-12-24.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// Far tree impostors (they take the place of the real trees between 520 and 700 m, out to 5.4 km): camera-facing quads placed on
// world-anchored grids. The species is drawn by lot like that of the real trees (FarTrees.hpp). Band k covers [BAND_INNER * 2^k, BAND_INNER * 2^(k+1)) with cells of
// CELL0 * 2^k (constant on screen); one impostor per cell where the biome's tree density says so, standing for
// density * cell^2 trees (a single tree in band 0, a clump beyond). Neighbouring bands change places tree by tree.
// Per vertex: cheap rejections first (band ring, frustum at two heights), then height / water / biome.

#include "scene_common.glsl"
#include "density.glsl"
#include "climate.glsl"
#include "vegetation_common.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
#define SURFACE_BINDING 1
#include "surface_cache.glsl"

/** FarTrees::Shape */
struct FarTree {
    vec4 size;  // x, y: least and greatest height (m), z: radius of the crown / height, w: where the crown starts / height
    vec4 color; // rgb: colour of the leaves, w: form
};

// FarTrees.hpp
const int FAR_TEMPERATURES = 16;
const float FAR_COLDEST = -30.0;
const float FAR_TEMPERATURE_STEP = 5.0;
const int FAR_HUMIDITIES = 8;
const int FAR_LOTS = 32;
const int FAR_SPECIES = 128;

layout (std430, set = 0, binding = 4) readonly buffer FarTreeTables {
    FarTree farTrees[FAR_SPECIES];
    uint farLots[];
};

layout (location = 0) out vec3 outRelPos;
layout (location = 1) out vec2 outUV;       // x: -1 .. 1 across, y: 0 (ground) .. 1 (top)
layout (location = 2) flat out uvec3 outInfo; // x: form (FarTrees::Form), y: hash, z: trees of the clump
layout (location = 3) flat out vec3 outRight;
layout (location = 4) flat out vec3 outToCam;

// rgb: albedo of the leaves, w: where the crown starts, 0 (ground) .. 1 (top)
layout (location = 5) flat out vec4 outCrown;

// share of it that is under snow
layout (location = 6) flat out float outSnow;

const int BANDS = 3;              // GPCFarTrees::BANDS
const int SIDE = 272;             // GPCFarTrees::SIDE: cells per side of a band's square (2 * outer / cell)
const int BLOCK = 16;             // GPCFarTrees::BLOCK: the instances follow one another in blocks of BLOCK^2 cells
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
    outInfo = uvec3(0u);
    outRight = vec3(0.0);
    outToCam = vec3(0.0);
    outCrown = vec4(0.0);
    outSnow = 0.0;
}

/** The species that a lot (0 .. 1) draws in a biome; the climates between those of the table mix by the other two random numbers. */
FarTree farTreeAt(uint biome, float temperature, float humidity, float lot, vec2 random) {
    int t = clamp(int(floor((temperature - FAR_COLDEST) / FAR_TEMPERATURE_STEP + random.x)), 0, FAR_TEMPERATURES - 1);
    int h = clamp(int(floor(humidity * float(FAR_HUMIDITIES - 1) + random.y)), 0, FAR_HUMIDITIES - 1);
    int i = ((int(biome) * FAR_TEMPERATURES + t) * FAR_HUMIDITIES + h) * FAR_LOTS + min(int(lot * float(FAR_LOTS)), FAR_LOTS - 1);
    return farTrees[farLots[i >> 2] >> (8 * (i & 3)) & 0xFFu];
}

/** 0 .. 1, size of a tree that grows when a share of all trees is there. lot: 0 .. 1, when its turn comes */
float grown(float share, float lot) { return clamp((share * 1.1 - lot) * 10.0, 0.0, 1.0); }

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
    int block = local / (BLOCK * BLOCK), within = local % (BLOCK * BLOCK);
    ivec2 coord = camCell + ivec2(block % (SIDE / BLOCK), block / (SIDE / BLOCK)) * BLOCK + ivec2(within % BLOCK, within / BLOCK) - SIDE / 2;
    uint seed = worldSeed(scene);
    uint h = hashLattice(ivec3(coord.x, 31 + band, coord.y), seed + 130u);
    vec2 jitter = vec2(float(h & 1023u), float((h >> 10) & 1023u)) / 1023.0;
    vec2 xz = (vec2(coord) + 0.1 + 0.8 * jitter) * cell;
    vec2 d2 = xz - cam.xz;
    float dist = length(d2);
    const float maxDistance = BAND_INNER * 8.0;

    // from there on the ground takes the colour of a forest (farAlbedo), and the last trees go one by one
    const float ALONE_FROM = 4300.0;
    if (dist < (band == 0 ? IMPOSTORS_FROM : inner * 0.95) || dist > outer * 1.05 || dist > maxDistance) { cull(); return; }
    // horizontal frustum test at two heights (the terrain height is not known yet)
    vec4 lo = scene.viewProj * vec4(d2.x, -300.0 - cam.y, d2.y, 1.0);  // trees grow between ~0 and ~9 km
    vec4 hi = scene.viewProj * vec4(d2.x, 9500.0 - cam.y, d2.y, 1.0);
    if (outsideX(lo, hi)) { cull(); return; }

    SurfaceSample column = surfaceAt(xz);
    InlandWater water = column.water;
    float ground = column.height;
    if (ground < 0.8 || column.lava > 0.0 || (water.kind != WATER_NONE && water.weight > 0.3 && ground < water.level - floodAt(xz).x + 0.6)) { cull(); return; }

    // like the trees near the camera: none on steep ground, and the biome of a slope only where there is one
    float steep = length(groundSlope(xz, surfaceLevel(xz)));
    if (steep > 0.75) { cull(); return; }
    BiomeSample bs = biomeSample(ground, inversesqrt(1.0 + steep * steep), column.temperature, column.humidity, column.zone, column.water);
    float density = mix(TREE_DENSITY[bs.primary], TREE_DENSITY[bs.secondary], bs.blend);
    float trees = density * cell * cell;
    if (float((h >> 20) & 1023u) / 1023.0 >= min(trees, 1.0) || column.mountain > 0.75) { cull(); return; }

    float temperature = column.temperature - 0.0065 * max(ground, 0.0);

    // above the tree line, like the species near the camera
    if (temperature < -14.0) { cull(); return; }
    uint hs = hashU(h ^ 0x5bd1e995u);
    uint more = hashU(hs ^ 0x2545F491u);
    vec4 random = vec4(uvec4(hs, hs >> 10, more, more >> 10) & 1023u) / 1023.0;
    uint biome = random.x < bs.blend ? bs.secondary : bs.primary;
    FarTree tree = farTreeAt(biome, temperature, column.humidity, random.y, random.zw);
    uint form = uint(tree.color.w);
    if (form == 0u) { cull(); return; }
    float clump = clamp(trees, 1.0, 24.0);

    // the scale of an instance: PlantPlacement.cpp
    float height = mix(tree.size.x, tree.size.y, float(hashU(more) & 1023u) / 1023.0) * (0.82 + 0.36 * float((more >> 20) & 1023u) / 1023.0);
    float single = 2.0 * tree.size.z * height;
    float width = single * sqrt(clump);

    // the clumps overlap
    if (band > 0) width *= 1.25;
    width = min(width, max(cell * 1.5, single));

    // at the edges of a band its trees give way to those of the neighbour one by one. If all shrank at once, a bare ring would be seen
    float lot = float(hashU(hs) & 1023u) / 1023.0;
    float fade = grown(band == 0 ? smoothstep(IMPOSTORS_FROM, IMPOSTORS_ONLY, dist) : smoothstep(inner * 0.95, inner * 1.05, dist), lot) *
                 (1.0 - grown(band < BANDS - 1 ? smoothstep(outer * 0.95, outer * 1.05, dist) : smoothstep(ALONE_FROM, maxDistance, dist), lot));
    if (fade <= 0.01) { cull(); return; }

    const vec2 CORNERS[4] = vec2[](vec2(1, 0), vec2(1, 1), vec2(-1, 0), vec2(-1, 1)); // triangle strip
    vec2 c = CORNERS[gl_VertexIndex];
    vec3 base = vec3(xz.x, ground - 2.5, xz.y) - cam; // sunk: the base height ignores the small surface noise
    vec3 toCam = normalize(vec3(-base.x, 0.0, -base.z));
    vec3 right = normalize(cross(vec3(0.0, 1.0, 0.0), toCam));

    // an upright card would shrink to a line for a viewer above. It leans back as far as he looks down, and the crown, as wide as it
    // is deep, covers the ground around the trunk. body: the middle of the crown and half of its height (m)
    float tall = height * fade + 2.5, radius = 0.5 * width * fade;
    vec2 body = 0.5 * tall * vec2(1.0 + tree.size.w, 1.0 - tree.size.w);
    vec3 middle = base + vec3(0.0, body.x, 0.0), eye = -normalize(middle);
    float down = clamp(eye.y, 0.0, 1.0), level = sqrt(1.0 - down * down);
    vec3 axis = vec3(0.0, level, 0.0) - vec3(toCam.x, 0.0, toCam.z) * down;
    float extent = length(vec2(body.y * level, radius * down));

    // along the axis the crown takes the part of the picture that it has on an upright card, the foot of the trunk cuts it off
    float lowest = clamp(tree.size.w + 0.5 * (1.0 - tree.size.w) * (1.0 - body.x * level / extent), 0.0, tree.size.w);
    c.y = mix(lowest, 1.0, c.y);
    vec3 rel = middle + right * c.x * radius + axis * extent * (2.0 * (c.y - tree.size.w) / (1.0 - tree.size.w) - 1.0);
    outRelPos = rel;
    outUV = c;
    outInfo = uvec3(form, hs, uint(clump + 0.5));
    vec3 leaves = sqrt(tree.color.rgb);
    leaves.b = leafBlue(leaves);
    vec3 crown = leaves * leaves * mix(LEAF_REFLECTANCE, BLOSSOM_REFLECTANCE, blossomShare(leaves));
    float load = snowLoad(bs, vec3(xz.x, ground, xz.y), 1.0, column.heat);
    outCrown = vec4(crown, tree.size.w);
    outSnow = load * snowOpacity(load);
    outRight = right;
    outToCam = toCam;
    gl_Position = scene.viewProj * vec4(rel, 1.0);
}
