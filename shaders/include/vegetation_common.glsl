//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// Vegetation vertex / instance layouts shared by vegetation.vert and grass.vert.

struct VegetationVertex {
    vec3 position;
    uint packed; // 0-15 normal (oct snorm8 x2), 16-29 sqrt(albedo) R5 G5 B4, 30-31 material
};

// InstanceKind (TreeGenerator.hpp); from KIND_WET_ROCK on in a cave
const uint KIND_PLANT = 0u;
const uint KIND_ROCK = 1u;
const uint KIND_WET_ROCK = 2u;
const uint KIND_ICE = 3u;
const uint KIND_CRYSTAL = 4u;
const uint KIND_MUSHROOM = 5u;
const uint KIND_DRY_ROCK = 6u;
const uint KIND_TIMBER = 7u;

// not in a cave: what lies against the foot of a plant, roots, parts of trees, opened leaf cards
const uint KIND_GROUND = 8u;
const uint KIND_ROOT = 9u;
const uint KIND_PART = 10u;
const uint KIND_TWIG = 11u;

struct VegetationInstance {
    vec4 positionYaw; // xyz relative to the camera's LOD-0 chunk origin, w yaw

    // x scale, y tint + 4 (MAT_* + 64 LeafShape; mounds: + 64 (MAT_* of the ground + 1)), z KIND_*, plants + flexibility / 5 (0 .. 2, VegetationMesh),
    // w vertical / horizontal scale; plants: moss (0 .. 15) + reach of the twigs in card lengths / 8; roots: moss; parts and twigs: number of their tree.
    // Twigs: positionYaw.x first vertex of the card
    vec4 params;

    // xy slope of the ground, z its height above the instance (m), w biome 6 | biome 6 | blend 6 | moss 6 as a number; -1: no soil.
    // Parts: xyz colour of the bark they are made of, 0: the mesh has colours of its own
    vec4 foot;

    // m sideways per m of height, rad: how the wind bends the instance of the TLAS; x of a plant without flexibility: plantTilt.
    // Roots and dried puddles: GroundPatch.bend, mounds: twist is the place of their GroundRelief in the buffer
    vec2 lean;
    float twist;

    // bits 0-6 load of snow, 7 frozen, 8-23 boughs that have shed theirs, 24 cushion, 25-31 how high it stands; no cushions: 31 an animal may shade it
    uint snow;
};

uint instanceKind(VegetationInstance inst) { return uint(inst.params.z + 0.5); }

/** Vertical / horizontal scale: other things stand in params.w of a plant, the moss in that of its roots. */
float verticalScale(VegetationInstance inst) {
    uint kind = instanceKind(inst);

    // parts and twigs: number of their tree
    if (kind == KIND_PART || kind == KIND_TWIG) return 1.0;

    return kind == KIND_PLANT || kind == KIND_ROOT ? 1.0 : inst.params.w;
}

vec3 unpackVegetationNormal(uint packed) {
    vec2 e = vec2(float(int(packed << 24) >> 24), float(int(packed << 16) >> 24)) / 127.0;
    vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    if (n.z < 0.0) {
        n.xy = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    }
    return normalize(n);
}

vec3 unpackVegetationAlbedo(uint packed) {
    uint albedo = (packed >> 16) & 0x3FFFu;
    return vec3(float(albedo & 31u) / 31.0, float((albedo >> 5) & 31u) / 31.0, float((albedo >> 10) & 15u) / 15.0);
}

/**
 * Blue of a leaf (sqrt-stored like red and green), whose own bits hold the card data: it follows green, pink blossom has more
 * and leaves under snow (red as strong as green) as much.
 */
float leafBlue(vec3 albedo) {
    float ratio = albedo.r / max(albedo.g, 0.02);

    // cherry 1.25 - 1.42; the reddest leaves of a ginkgo reach 1.24
    float pink = smoothstep(1.22, 1.25, ratio) * (1.0 - smoothstep(1.45, 1.53, ratio));
    float snowy = smoothstep(0.965, 0.985, ratio) * (1.0 - smoothstep(1.02, 1.04, ratio));

    // 0.62: 0.38 x the green
    return albedo.g * mix(mix(0.62, 1.18, pink), 1.04, snowy);
}

// the leaf colours of the species name a hue: a leaf reflects some 5, 10 and 3 % of red, green and blue light. Petals
// and snow stay brighter. The crowns then match canopyColor (climate.glsl) of the forests further away
const vec3 LEAF_REFLECTANCE = vec3(0.49, 0.49, 0.50);
const vec3 BLOSSOM_REFLECTANCE = vec3(0.72);

/** uv.x of what is left of a limb; uv.y: yaw (rad) of the trunk it stands on */
const float TRUNK_BESIDE = 200.0;

/** Whether leaves are blossom or under snow (leafBlue), 0 .. 1; albedo: sqrt-stored. */
float blossomShare(vec3 albedo) { return smoothstep(0.75, 1.0, albedo.b / max(albedo.g, 0.02)); }

// snow on plants and stones: like the one on the ground; a crown full of it shows this share of it from afar, the rest is needles
const vec3 SNOW_ALBEDO = vec3(0.88, 0.90, 0.94);
const float SNOW_CROWN_SHARE = 0.36;

/** Snow is so much brighter than needles that a tenth of it is seen: thin snow has to be thinner still. */
float snowOpacity(float load) {
    float thick = min(load / 0.5, 1.0);
    return thick * thick;
}

// m: SnowMesh.hpp
const float SNOW_THICKEST = 0.16;

// outKind of the cushions: neither a card nor blossom
const uint SNOW_CUSHION = 3u | 1u << 5;

// snow on a stone or a log: bits 5 and 30 (mound), all MAT_SNOW under a full cover of snow
const uint SNOW_BANK = 4u | 1u << 5 | 4u << 9 | 5u << 15 | 1u << 21 | 63u << 23 | 1u << 30;

/** Colour of the soil at the foot and the share of moss there, as a number that stays exact when it is interpolated between equal values. */
// m above the ground up to which the vertices of a trunk know the soil
const float SOIL_CARRIED = 5.0;

float packSoil(vec3 color, float moss) {
    uvec4 q = uvec4(clamp(vec4(sqrt(color), moss), 0.0, 1.0) * vec4(31.0, 31.0, 15.0, 7.0) + 0.5);
    return float(q.r | q.g << 5 | q.b << 10 | q.a << 14);
}

/** Its square root, moss. */
vec4 unpackSoil(float number) {
    uint q = uint(number + 0.5);
    return vec4(uvec4(q, q >> 5, q >> 10, q >> 14) & uvec4(31u, 31u, 15u, 7u)) / vec4(31.0, 31.0, 15.0, 7.0);
}

mat3 yawRotation(float yaw) {
    float c = cos(yaw), s = sin(yaw);
    return mat3(vec3(c, 0, -s), vec3(0, 1, 0), vec3(s, 0, c)); // x' = c x + s z, z' = -s x + c z
}

/** The mesh turned so that its x axis rises by an angle. */
mat3 tiltRotation(float tilt) {
    float c = cos(tilt), s = sin(tilt);
    return mat3(vec3(c, s, 0), vec3(-s, c, 0), vec3(0, 0, 1));
}

/** rad, how steeply the x axis of a fallen trunk rises (Plant::tilt); only what does not bend in the wind has one. */
float plantTilt(VegetationInstance inst) { return inst.params.z == float(KIND_PLANT) ? inst.lean.x : 0.0; }
