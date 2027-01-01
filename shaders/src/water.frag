#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
#extension GL_EXT_ray_query : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_shader_explicit_arithmetic_types_int16 : require
//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// Sea surface: Gerstner normal (vertex) + fine noise ripples, Schlick Fresnel (F0 = 0.02), sun glint, and ray-traced
// reflections: the reflected ray is tested against the terrain TLAS; a hit is shaded like the terrain itself
// (interpolated triangle normal from the vertex / index pools, sun shadow ray included), a miss shows the far mountains
// (far_colors.glsl) or the sky.

#include "terrain_common.glsl"
#include "scene_common.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (std430, set = 0, binding = 0) readonly buffer Vertices { PackedVertex vertices[]; };
layout (std430, set = 0, binding = 1) readonly buffer Indices { uint16_t indices[]; };
layout (std430, set = 0, binding = 2) readonly buffer Chunks { ChunkEntry chunks[]; };
layout (set = 0, binding = 3) uniform accelerationStructureEXT tlas;
#define MAT_BINDING 4
#define GI_BINDING 6
#define SURFACE_BINDING 7
#define NEAR_WATER_BINDING 11

#include "terrain_shading.glsl"
#include "water_waves.glsl"
#define FALLING_BINDING 10
#include "falling_water.glsl"
#include "river_flow.glsl"
#include "far_colors.glsl"

layout (location = 0) in vec3 inRelPos;
layout (location = 1) in vec3 inWorldPos;
layout (location = 2) in vec3 inNormal;
layout (location = 3) in float inWaveFade;
layout (location = 4) in float inSwamp;
layout (location = 5) in float inRiver;
layout (location = 6) flat in int inFalls;
layout (location = 7) in float inLift;
layout (location = 8) in float inShare;
layout (location = 9) in vec4 inBreakers;
layout (location = 10) in float inClimb;
layout (location = 0) out vec4 outColor;

const float REFLECTION_DISTANCE = 6000.0;

/** The sky in the water. The deck of a storm is dark and hides the bright halo of the sun. */
vec3 mirroredSky(vec3 r, SkyLight sky) {
    vec3 color = skyColor(r, sky);
    if (sky.overcast <= 0.0) return color;
    float bright = dot(color, vec3(0.2126, 0.7152, 0.0722)), excess = max(bright - 0.2, 0.0);
    return color * deckShade(sky) * mix(1.0, (min(bright, 0.2) + 0.25 * excess / (0.25 + excess)) / max(bright, 1e-5), sky.overcast);
}

// reflected radiance along r from the water point (camera-relative position rel)
vec3 reflectedRadiance(vec3 rel, vec3 r, SkyLight sky) {
    vec3 origin = rel + scene.cameraFrac.xyz + vec3(0.0, 0.05, 0.0);
    rayQueryEXT query;
    rayQueryInitializeEXT(query, tlas, gl_RayFlagsOpaqueEXT, 0xFF, origin, 0.0, r, REFLECTION_DISTANCE);
    while (rayQueryProceedEXT(query)) {
    }
    if (rayQueryGetIntersectionTypeEXT(query, true) != gl_RayQueryCommittedIntersectionTriangleEXT) {
        vec3 land;
        if (mirroredLand(rel + cameraWorld(scene), r, length(rel), land)) return land;

        // moon / stars on still water
        return mirroredSky(r, sky) + nightSky(r, sky, 0.0, scene.cameraFrac.w);
    }
    float t = rayQueryGetIntersectionTEXT(query, true);
    uint slot = uint(rayQueryGetIntersectionInstanceCustomIndexEXT(query, true));
    if (slot >= VEGETATION_INSTANCE_BIT) {
        // trees: flat foliage tone, half in the sun (no vegetation buffers bound here), little of the sky inside a crown
        vec3 hitRel = rel + r * t;
        float lit = KEY_ON ? 0.5 * distantShadow(hitRel + cameraWorld(scene), KEY_DIR) : 0.0;
        vec3 foliage = ((slot & ROCK_INSTANCE_BIT) != 0u ? vec3(0.20, 0.19, 0.17) : vec3(0.05, 0.10, 0.03)) * (KEY_COLOR * lit + 0.35 * SKY_AMBIENT);
        return sceneFog(foliage, r * (length(rel) + t), scene);
    }
    uint primitive = uint(rayQueryGetIntersectionPrimitiveIndexEXT(query, true));
    vec2 bary = rayQueryGetIntersectionBarycentricsEXT(query, true);
    uvec4 mesh = chunks[slot].mesh;
    uint base = (mesh.y + primitive) * 3u;
    PackedVertex v0 = vertices[mesh.x + uint(indices[base])];
    PackedVertex v1 = vertices[mesh.x + uint(indices[base + 1u])];
    PackedVertex v2 = vertices[mesh.x + uint(indices[base + 2u])];
    vec3 n = normalize(decodeNormal(v0.normalOct) * (1.0 - bary.x - bary.y) + decodeNormal(v1.normalOct) * bary.x +
                       decodeNormal(v2.normalOct) * bary.y);
    n = supportedNormal(n, cross(v1.local - v0.local, v2.local - v0.local));

    vec3 hitRel = rel + r * t;
    bool final;
    vec3 color = shadeTerrain(hitRel, n, final);
    // fog over the whole optical path (camera -> water -> hit), seen along the reflected direction
    return sceneFog(color, r * (length(rel) + t), scene);
}

/** m of water above a stone behind the water point, seen along -v; STONE_DEPTH: none there. */
const float STONE_DEPTH = 1.5;
float waterOverStone(vec3 rel, vec3 v) {
    rayQueryEXT query;
    rayQueryInitializeEXT(query, tlas, gl_RayFlagsOpaqueEXT, ROCK_RAY_MASK, rel + scene.cameraFrac.xyz, 0.0, -v, STONE_DEPTH / max(v.y, 0.3));
    while (rayQueryProceedEXT(query)) {
    }
    bool none = rayQueryGetIntersectionTypeEXT(query, true) != gl_RayQueryCommittedIntersectionTriangleEXT;
    return none ? STONE_DEPTH : rayQueryGetIntersectionTEXT(query, true) * max(v.y, 0.3);
}

/**
 * One straight piece of a crack from (0, 0) along x, thinner toward its end. q: along and across, width: m at its thick end,
 * foot: what iceCracks gets, along the same axes. Adds to cracks: x: its opening, y: its face down in the ice.
 */
void addCrack(inout vec2 cracks, vec2 q, float reach, float width, float footAcross, float pixel) {
    float u = abs(q.x) / reach;
    if (u >= 1.0) return;
    float taper = 1.0 - u * u, wide = width * taper;
    cracks.x = max(cracks.x, (1.0 - smoothstep(0.5 * wide, 0.5 * wide + pixel, abs(q.y))) * min(1.0, wide / pixel));

    // 0 at the surface, 1 at the foot
    float down = q.y / (abs(footAcross) > 1e-3 ? footAcross : 1e-3);
    if (down > 0.0 && down < taper) cracks.y = max(cracks.y, (1.0 - down / taper) * min(1.0, 20.0 * width) * min(1.0, abs(footAcross) / pixel));
}

/**
 * Cracks in ice: long and slightly bent, some with branches, of two sizes. at: in the chunk of the camera, foot: m by which the
 * foot of a crack seems to lie beside its opening, dx, dy: screen derivatives of at. x: openings, y: faces seen through the ice
 */
vec2 iceCracks(vec2 at, vec2 foot, vec2 dx, vec2 dy) {
    vec2 cracks = vec2(0.0), world = at + vec2(scene.cameraChunk.xz) * CHUNK_SIZE0;
    vec2 bent = at + 0.7 * gradientNoiseSlope(vec3(world / 9.0, 3.1), 83u).xz + 0.06 * gradientNoiseSlope(vec3(world / 0.9, 4.1), 84u).xz;
    [[dont_unroll]] for (int k = 0; k < 18; ++k) {
        // cells of 32 and of 12.8 m, a crack reaches at most one cell beyond its own
        int cells = k < 9 ? 2 : 5;
        float size = CHUNK_SIZE0 / float(cells);
        vec2 q = bent / size;
        ivec2 cell = ivec2(floor(q)) + ivec2(k % 3, (k / 3) % 3) - 1;
        uint h = hashLattice(ivec3(cell.x + scene.cameraChunk.x * cells, cells, cell.y + scene.cameraChunk.z * cells), 226u), g = finishHash(h ^ 0x9e3779b9u);
        if ((h & 15u) >= 15u) continue;
        float angle = 6.2831853 * float((h >> 4) & 255u) / 256.0, reach = size * (0.45 + 0.5 * float((h >> 12) & 15u) / 15.0);
        float width = (k < 9 ? 0.085 : 0.035) * (0.35 + float((h >> 16) & 15u) / 15.0);
        vec2 from = bent - (vec2(cell) + vec2((h >> 20) & 63u, h >> 26) / 63.0) * size;
        vec2 along = vec2(cos(angle), sin(angle)), across = vec2(-along.y, along.x);
        vec2 place = vec2(dot(from, along), dot(from, across));
        if (abs(place.x) > reach * 1.3 || abs(place.y) > 0.8 * reach) continue;
        float bow = 0.25 * (float(g & 15u) / 7.5 - 1.0) / reach;
        place.y -= bow * place.x * place.x;
        addCrack(cracks, place, reach, width, dot(foot, across), max(abs(dot(dx, across)) + abs(dot(dy, across)), 0.002));

        // branches to one side each
        [[dont_unroll]] for (int b = 0; b < 2; ++b) {
            uint l = g >> (4 + 12 * b);
            float start = reach * (float(l & 15u) / 10.0 - 0.75), turn = (0.35 + 0.6 * float((l >> 4) & 7u) / 7.0) * ((l & 128u) != 0u ? 1.0 : -1.0);
            vec2 way = cos(turn) * along + sin(turn) * across, side = vec2(-way.y, way.x), past = place - vec2(start, 0.0);
            vec2 local = vec2(cos(turn) * past.x + sin(turn) * past.y, cos(turn) * past.y - sin(turn) * past.x);
            if (local.x > 0.0) addCrack(cracks, local, reach * (0.2 + 0.4 * float((l >> 8) & 7u) / 7.0), 0.6 * width, dot(foot, side), max(abs(dot(dx, side)) + abs(dot(dy, side)), 0.002));
        }
    }
    return cracks;
}

// Ice: inland water freezes below LAKE_FREEZES (air temperature at the water level), the sea below -7 degC as floes
// broken by leads of open water. Matte white-blue with pressure cracks and wind-blown snow, a faint clear-coat
// reflection; lit like the ground (RT sun shadow, cloud shadow, GI ambient). The snow has the drifts, the texture and the
// glints of the snow on land (terrain_shading.glsl). dpdx, dpdy: screen derivatives of rel
vec3 shadeIce(vec3 p, vec3 rel, vec3 sunDir, float snow, vec3 dpdx, vec3 dpdy) {
    vec2 cracks = vec2(0.0);
    float clear = 0.0;
    if (snow < 1.0) {
        // black (clear) ice patches
        clear = smoothstep(0.1, 0.6, gradientNoise(vec3(p.xz * 0.012, 5.1), 85u));

        // the foot of a crack 0.4 m deep as the eye sees it, refracted
        vec2 foot = -rel.xz / max(length(rel), 1e-3);
        cracks = iceCracks(rel.xz + scene.cameraFrac.xz, 0.4 * foot / sqrt(1.77 - dot(foot, foot)), dpdx.xz, dpdy.xz);
    }
    vec3 albedo = mix(vec3(0.55, 0.68, 0.78), vec3(0.20, 0.30, 0.36), clear * (1.0 - snow));

    // white in the clear ice, dark water in the white one
    cracks *= 1.0 - snow;
    float shine = smoothstep(0.2, 0.6, clear);
    albedo = mix(albedo, mix(vec3(0.40, 0.53, 0.62), vec3(0.70, 0.79, 0.83), shine), (0.3 + 0.3 * shine) * cracks.y);
    albedo = mix(albedo, mix(vec3(0.17, 0.28, 0.35), vec3(0.76, 0.83, 0.86), shine), 0.9 * cracks.x);
    const vec3 UP = vec3(0.0, 1.0, 0.0);
    vec3 n = UP, chunkPos = rel + scene.cameraFrac.xyz, white = vec3(0.88, 0.90, 0.94);
    float away = length(rel);
    if (snow > 0.0) {
        // on the even ice low sun would show every scratch of the texture again in each of its tiles: only a little of it, near the eye
        float cavity = 1.0, detail = 0.35 * (1.0 - smoothstep(30.0, 90.0, away));
        n = snowRelief(chunkPos, scene.cameraChunk.xyz, UP, 0.11 * snow, away, cavity);
        white *= mix(1.0, cavity, 0.5);
        if (detail > 0.0) {
            vec2 tiles = materialTilesPerChunk(MAT_SNOW), scale = tiles / CHUNK_SIZE0;
            MatTap tap = materialStochastic(chunkPos.xz * scale, scene.cameraChunk.xz * ivec2(tiles), MAT_SNOW, dpdx.xz * scale, dpdy.xz * scale);
            white *= mix(vec3(1.0), 0.4 + 0.6 * tap.albedoHeight.rgb / max(materialMean(MAT_SNOW), vec3(0.004)), detail);
            vec2 grain = (tap.surface.xy * 2.0 - 1.0) * materialRelief(MAT_SNOW) * detail * snow;
            n = normalize(n + vec3(grain.x, 0.0, grain.y));
        }
    }
    albedo = mix(albedo, white, snow);
    vec3 keyDir = KEY_DIR;
    float sun = KEY_ON ? max(dot(n, keyDir), 0.0) * sunVisibility(rel, UP, keyDir) * distantShadow(p, keyDir) : 0.0;
    vec3 lit = albedo * (KEY_COLOR * sun + ambientIrradiance(rel, n, n, 0.0));

    // from below only what shines through it
    if (rel.y > 0.0) return lit * iceLight(snow) * vec3(0.75, 1.0, 1.1);
    vec3 v = normalize(-rel);
    if (snow > 0.5 && sun > 0.0) lit += KEY_COLOR * sun * snow * glints(chunkPos, scene.cameraChunk.xyz, n, normalize(v + keyDir), away * PIXEL, SPARKLE_SNOW);
    float fresnel = 0.02 + 0.98 * pow(1.0 - max(v.y, 0.0), 5.0);
    vec3 r = reflect(-v, UP);
    lit = mix(lit, skyColorNoDiscAt(r, SKY_LIGHT, 0.0) * deckShade(SKY_LIGHT), fresnel * (1.0 - snow) * 0.5);
    float sparkle = pow(max(dot(normalize(v + sunDir), UP), 0.0), 400.0) * 1.5 * (1.0 - snow) * sun;
    return lit + SUN_COLOR * sparkle + headlampLight(rel, rel, n, n, v, albedo, 0.4, vec3(0.02), 0.0);
}

/** Slope of the smallest ripples, 20 and 9 cm long, about 1. at: in the chunk of the camera. */
vec2 smallRipples(vec2 at, float t) {
    const int LARGE = 320, SMALL = 720;
    ivec3 chunk = ivec3(scene.cameraChunk.x, 0, scene.cameraChunk.z);
    vec3 q = vec3(at.x, 0.0, at.y) * (float(LARGE) / 64.0) + vec3(0.0, 0.9 * t, 0.0), s = vec3(at.x, 0.0, at.y) * (float(SMALL) / 64.0) + vec3(0.0, 1.5 * t, 0.0);
    return gradientNoiseSlope(chunk * LARGE + ivec3(floor(q)), fract(q), 224u).xz + 0.7 * gradientNoiseSlope(chunk * SMALL + ivec3(floor(s)), fract(s), 225u).xz;
}

/** Bubbles of two sizes, 6 and 15 per m. at: in the chunk of the camera, so fine a pattern needs it. */
float foamBubbles(vec2 at, float t) {
    const ivec3 LARGE = ivec3(384), SMALL = ivec3(960);
    ivec3 chunk = ivec3(scene.cameraChunk.x, 0, scene.cameraChunk.z);
    return chunkNoise(vec3(at.x, t * 0.5 * 64.0 / float(LARGE.y), at.y), chunk, LARGE, 221u) +
           0.6 * chunkNoise(vec3(at.x, t * 0.7 * 64.0 / float(SMALL.y), at.y), chunk, SMALL, 222u);
}

/**
 * Slope of the rings that run away from drinking animals, beyond the reach of nearRipple. rel: relative to the camera,
 * level: m, of the water, dx, dy: how far the next pixels are (m)
 */
vec2 drinkRings(vec3 rel, float level, vec2 dx, vec2 dy) {
    const float NEAREST = 11.0, FARTHEST = 60.0, SPEED = 0.85;
    float away = length(rel);
    int count = int(fallingPlaces[inFalls].direction.x);
    vec2 slope = vec2(0.0);
    if (count == 0 || away < NEAREST || away > FARTHEST) return slope;

    // what is seen from afar are the longer waves
    float wave = 0.36 * clamp(away / 13.0, 1.0, 2.6);
    [[dont_unroll]] for (int k = 0; k < count; ++k) {
        FallingPlace ring = fallingPlaces[inFalls + FIRST_RING + k];
        vec2 d = rel.xz - ring.lip.xz;
        float r = length(d), begun = SPEED * ring.direction.x, over = SPEED * ring.direction.y;
        if (r > 5.0 || r > begun || r < over || abs(level - ring.lip.y) > 0.3) continue;
        vec2 out0 = d / max(r, 1e-3);

        // one sip is stronger than the other
        float along = r - begun, sips = 0.6 + 0.4 * sin(3.3 * along + 6.2831853 * ring.direction.z) * sin(1.3 * along);
        float strong = smoothstep(0.0, 0.4, begun - r) * smoothstep(over, over + 0.4, r + 1e-3 + 0.4 * step(over, 0.0)) * smoothstep(5.0, 3.0, r) * exp(-r / 2.2);
        float resolved = 1.0 - smoothstep(0.35, 0.8, (abs(dot(dx, out0)) + abs(dot(dy, out0))) / wave);
        slope += out0 * ring.lip.w * sips * strong * resolved * cos(6.2831853 * along / wave);
    }
    return slope * 1.2 * smoothstep(NEAREST, 14.0, away) * (1.0 - smoothstep(45.0, FARTHEST, away));
}

void main() {
    bool inland = inSwamp >= 0.0;
    bool swamp = inland && inSwamp >= 0.5;
    bool river = inland && !swamp;

    // farther away far_terrain.frag draws it
    if (!insideDetail(vec3(inWorldPos.x, cameraWorld(scene).y, inWorldPos.z), -2.0, scene)) discard;
    if (river && inRiver < 0.5) discard; // coarse far grid cells: water ends halfway to a dry vertex

    // the grid climbs a cliff beside a waterfall to the dry ground above it: no water stands so steep
    vec3 resting = vec3(inRelPos.x, inRelPos.y - inLift, inRelPos.z), up = cross(dFdx(resting), dFdy(resting));
    if (river && abs(up.y) < 0.75 * length(up)) discard;

    // the rear slopes of the waves: whatever is drawn after them hides them. Not near the eye, a crest may roll over it
    vec3 dpdx = dFdx(inRelPos), dpdy = dFdy(inRelPos), face = cross(dpdx, dpdy);
    if (!inland && (cameraFlags(scene) & CAMERA_IN_WATER) == 0u && length(inRelPos) > 6.0 && dot(face, inRelPos) * sign(face.y) > 0.0) discard;
    vec3 p = inWorldPos;
    float t = scene.cameraFrac.w;

    SurfaceSample column = surfaceAt(p.xz);

    // the caves below the land are dry; only where the open sea is near does it reach below the rock
    if (!inland && column.height > SEA_LEVEL + 4.0 && lowestAround(p.xz, column.height) > SEA_LEVEL + 4.0) discard;

    // the river is drawn from a weight of 0.5 on (above): the sea does not cross it, they only overlap a little. Not where the
    // cells of the inland water are wider than a small river: its surface has gaps there, the sea lies flat below it and fills the bed
    if (!inland && column.water.kind == WATER_RIVER && column.water.weight > 0.6 && column.water.level > SEA_LEVEL &&
        inlandCellAt(max(abs(inRelPos.x), abs(inRelPos.z))) < 6.0) discard;

    // at a waterfall: no surface where the water falls (falling_water.vert draws it), foam around its foot
    float white = 0.0;
    float stirred = 0.0, broken = 0.0;
    int falls = river ? int(fallingPlaces[inFalls].lip.x) : 0;
    [[dont_unroll]] for (int k = 1; k <= falls; ++k) {
        FallingPlace fall = fallingPlaces[inFalls + k];
        vec2 into = fall.direction.xy, from = p.xz - fall.lip.xz;
        float along = dot(from, into), across = abs(dot(from, vec2(-into.y, into.x)));
        if (abs(along) > 120.0 || across > fall.lip.w + 120.0) continue;
        float level = p.y - inLift;
        if (level > fall.direction.z + 0.5 && abs(level - column.water.level) > 0.5) discard;
        if (level > fall.direction.z + 0.6) continue;
        float strength = poolStrength(p.xz, fall);
        if (strength < POOL_CALM) continue;

        // white on the crests
        PoolWave wave = poolWave(p.xz, fall, strength, t);
        stirred += wave.height;
        broken = max(broken, strength);
        white = max(white, smoothstep(0.25, 1.05, 1.1 * strength + 0.6 * wave.churn + 0.3 * wave.height) * smoothstep(0.03, 0.35, strength));
    }

    // slope of the waves of a pool from the neighbouring pixels: their noises are too dear to evaluate thrice
    vec2 dx = dFdx(p.xz), dy = dFdy(p.xz);
    float area = dx.x * dy.y - dx.y * dy.x;
    vec2 stirredSlope = vec2(dFdx(stirred) * dy.y - dFdy(stirred) * dx.y, dFdy(stirred) * dx.x - dFdx(stirred) * dy.x);
    stirredSlope = clamp(stirredSlope / (abs(area) > 1e-9 ? area : 1e-9), -1.5, 1.5) * (1.0 - smoothstep(150.0, 600.0, length(inRelPos)));

    // the ground that is drawn lies up to metres beside its base height: without its noise the water ended far from the
    // sand. Not where the water is deep in any case, and not far away
    float ground = column.height, over = p.y - ground;
    float exact = swamp ? 0.0 : (1.0 - smoothstep(5.0, 9.0, over)) * (1.0 - smoothstep(200.0, 300.0, length(inRelPos)));
    if (exact > 0.0) ground += exact * groundNoise(vec3(p.x, p.y - inLift, p.z), column, worldSeed(scene));
    float waterDepth = max(p.y - ground, 0.0);

    // the waves of the shore
    float sea = inland ? 0.0 : fallingPlaces[inFalls].lip.z, clock = fallingPlaces[inFalls].lip.w;
    float still = SEA_LEVEL - column.height, raised = ground - column.height, land = ground - SEA_LEVEL, climb = 0.0;
    float breakers = inland ? 0.0 : shoreWaves(inBreakers.z, still, clock, sea);
    vec2 washed = vec2(0.0);

    // 0 on the sand, 1 in the sea beside it
    float afloat = 1.0;
    ShoreSheet sheet = ShoreSheet(0.0, 0.0, 0.0, 0.0);
    float gathers = 0.5;
    bool shallow = !inland && still < shoreDepth(sea) && still > -5.0 && inRiver > 0.0, beach = shallow && land > 0.0;
    if (shallow) {
        if (land > -SHEET_ENDS) sheet = shoreSheet(p.xz, breakers, inBreakers.w, still, sea);
        sheet.line *= inRiver;
        sheet.top *= inRiver;
        if (beach) {
            // on the sand the triangles carry only a skin: how much water stands there follows from how high the wave has climbed
            climb = length(inRelPos) < SAND_REACH ? knownClimb(inRelPos.xz + scene.cameraFrac.xz) : -1.0;
            climb = climb < 0.0 ? inClimb : mix(climb, inClimb, smoothstep(SAND_REACH - 12.0, SAND_REACH, length(inRelPos)));

            // the front breaks up at the bumps of the sand, and its foam stays behind in the bays between them
            if (length(inRelPos) < 60.0) {
                float bumps = gradientNoise(vec3(p.xz * 0.9, 4.3), 224u);

                // another one for each sheet, shoreSheet
                float fine = gradientNoise(vec3(p.xz * 3.1, 0.618 * floor(breakers + 0.5 * shoreFront(sea))), 224u);
                climb += 0.07 * min(sheet.top, 1.0) * bumps + 0.02 * fine;
                gathers = smoothstep(-0.25, 0.45, bumps + 0.7 * fine);
            }
            waterDepth = max(shoreSheetDepth(sheet, climb), 0.0);
        }
        if (land > -SHEET_ENDS) washed = shoreSheetFoam(sheet, climb, gathers, sea);
        afloat = smoothstep(0.0, 0.7, -land);
    }

    // no water stands here, nor foam that a wave has left
    if (!swamp && waterDepth <= 0.0 && washed.y < 0.02 && (cameraFlags(scene) & CAMERA_IN_WATER) == 0u) discard;

    // the river: slower over its shallow banks
    vec4 flood = river ? floodAt(p.xz) : DRY_LAND;
    vec2 flow = river ? floodedFlow(flowAt(p.xz), flood, column.water.weight) * (0.35 + 0.65 * smoothstep(0.0, 1.2, p.y - inLift - column.height)) : vec2(0.0);
    float rapid = rapidShare(length(flow));
    bool flowing = dot(flow, flow) > 0.01;

    // 0 .. 1, a lake over hot springs
    float hot = river && column.water.kind != WATER_CRATER ? volcanicShare(column.zone) : 0.0;
    if (hot > 0.0) hot = smoothstep(0.35, 0.65, hot) * riversAndLakes(p.xz, surfaceLevel(p.xz)).y;

    SkyLight sky = SKY_LIGHT;
    vec3 sunDir = sky.sunDir;
    if ((cameraFlags(scene) & CAMERA_IN_ROCK) != 0u) {
        outColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    {
        float airT = column.temperature - 0.0065 * max(p.y, 0.0) + SPRING_WARMTH * hot;

        // swift water and the pool of a waterfall stay open longer
        float freezes = river ? LAKE_FREEZES - 5.0 * rapid - 6.0 * smoothstep(0.05, 0.4, broken) : inland ? LAKE_FREEZES : -7.0;
        bool frozen = airT < freezes;
        if (frozen && !inland) {
            frozen = smoothstep(0.05, 0.25, gradientNoise(vec3(p.xz * 0.004, 6.1), 86u) + 0.35 * gradientNoise(vec3(p.xz * 0.03, 7.1), 87u) +
                                            0.12 * (-7.0 - airT)) > 0.5;
        }
        if (frozen && (cameraFlags(scene) & CAMERA_IN_WATER) == 0u) {
            float snow = snowOnIce(p.xz, airT);
            outColor = vec4(sceneFog(shadeIce(p, inRelPos, sunDir, snow, dpdx, dpdy), inRelPos, scene), 1.0);
            return;
        }
    }

    // fine ripples on top of the Gerstner swell, fading with distance (no filtering: avoids horizon sparkle)
    FlowPhase phase;
    if (flowing) phase = flowPhase(p.xz, flow, t);
    vec2 ripple = flowing ? flowNoise(p.xz, 0.35, t * 0.35, phase, 77u).xy : gradientNoiseSlope(vec3(p.xz * 0.35, t * 0.6), 77u).xy;
    // still swamp water, calm lakes, rivers in between (the sea has the Gerstner swell on top)
    float rippleFade = (1.0 - smoothstep(40.0, 250.0, length(inRelPos))) * (swamp ? 0.12 : river ? 0.45 + 0.35 * smoothstep(0.5, 2.0, length(flow)) + 1.6 * rapid : 1.0);
    // far away (no geometry waves): broad noise waves keep the surface from looking like glass
    vec3 swell = flowing ? flowNoise(p.xz, 0.09, t * 0.1, phase, 78u) : gradientNoiseSlope(vec3(p.xz * 0.06, t * 0.15), 78u).xyw;
    float farFade = (1.0 - inWaveFade) * (1.0 - smoothstep(1500.0, 5000.0, length(inRelPos)));
    vec2 slope = ripple * 0.036 * rippleFade + swell.xy * 0.054 * farFade;
    if (rapid > 0.0) {
        // waves that stand while the water runs through them, white behind their crests and in flecks that drift away
        vec3 wave = rapidWave(p.xz, t, rapid);
        slope += wave.xy * (1.0 - smoothstep(200.0, 700.0, length(inRelPos)));
        float away = length(inRelPos);
        float streaks = away < 300.0 ? flowStreaks(p.xz, flow, 1.5, t * 0.2, phase, 117u) : 0.0;
        float crest = 1.8 * wave.z / max(rapid, 0.1);
        white = max(white, rapid * (0.62 * smoothstep(0.0, 0.7, crest + 1.6 * streaks + 0.8 * swell.z) + 0.25 * smoothstep(0.25, 0.6, crest)));
    }
    vec3 n = normalize(normalize(inNormal) - vec3(slope.x, 0.0, slope.y));

    if (river) n = normalize(n - vec3(stirredSlope.x, 0.0, stirredSlope.y));

    // the waves of the shore: normal from their slope, along the slope of the ground and across it
    ShoreWave shore = ShoreWave(0.0, 0.0);
    float steepness = 0.0;
    if (shallow) {
        const float E = 0.35;
        int level = surfaceLevel(p.xz);
        float depthX = SEA_LEVEL - surfaceHeight(p.xz + vec2(E, 0.0), level), depthZ = SEA_LEVEL - surfaceHeight(p.xz + vec2(0.0, E), level);

        // over the edge of the sheet it is that of the sand
        vec2 beside = still - vec2(depthX, depthZ);
        vec2 slope = beside + vec2(max(shoreSheetDepth(sheet, climb + beside.x), 0.0), max(shoreSheetDepth(sheet, climb + beside.y), 0.0)) - max(shoreSheetDepth(sheet, climb), 0.0);
        shore.foam = waterDepth > 0.0 ? washed.x : washed.y;
        if (!beach) {
            vec2 shift = inBreakers.z + E * inBreakers.xy;
            shore = shoreWave(breakers, inBreakers.w, sheet, still, still - raised, 0.0, sea, inShare);
            vec2 carried = vec2(shoreWave(shoreWaves(shift.x, depthX, clock, sea), inBreakers.w, sheet, depthX, depthX - raised, 0.0, sea, inShare).height,
                         shoreWave(shoreWaves(shift.y, depthZ, clock, sea), inBreakers.w, sheet, depthZ, depthZ - raised, 0.0, sea, inShare).height) - shore.height;
            slope = mix(slope, carried, afloat);
            shore.foam = mix(washed.x, shore.foam, afloat);
        }

        // the water on the sand trembles: else it is a mirror in which the dunes stand with sharp edges
        float trembles = (1.0 - afloat) * (1.0 - smoothstep(25.0, 60.0, length(inRelPos)));
        if (trembles > 0.0) slope += E * 0.045 * trembles * gradientNoiseSlope(vec3(p.xz * 1.7, t * 0.8), 224u).xy;
        shore.foam *= inRiver;
        slope *= inRiver / E;
        steepness = length(slope);
        n = normalize(n - vec3(slope.x, 0.0, slope.y) * (1.0 - smoothstep(150.0, 800.0, length(inRelPos))));
    }

    float away = length(inRelPos);
    if (away < 40.0 && (cameraFlags(scene) & CAMERA_IN_WATER) == 0u) {
        float rain = rainAt(p.xz).y * (1.0 - smoothstep(25.0, 40.0, away));
        vec2 ripples = rain > 0.0 ? rainRipples(p.xz, t, rain) : vec2(0.0);
        n = normalize(n - vec3(ripples.x, 0.0, ripples.y));
    }

    // rings, wakes and the water around the stones
    float splashed = 0.0;
    if (away < RIPPLE_REACH) {
        vec3 near = nearRipple(inRelPos + scene.cameraFrac.xyz, away);
        n = normalize(n - vec3(near.x, 0.0, near.y));
        splashed = near.z;
    }
    if (river) {
        vec2 rings = drinkRings(inRelPos, p.y - inLift, dx, dy);
        n = normalize(n - vec3(rings.x, 0.0, rings.y));
    }

    vec3 v = normalize(-inRelPos);
    float cosTheta = max(dot(n, v), 0.0);

    // stones that rise near the surface stand in shallow water. Here, where the least is kept over the ray
    float overStone = away < 40.0 && waterDepth < 1.2 ? mix(waterOverStone(inRelPos, v), STONE_DEPTH, smoothstep(25.0, 40.0, away)) : STONE_DEPTH;
    float fresnel = 0.02 + 0.98 * pow(1.0 - cosTheta, 5.0);
    vec3 deep = (swamp ? vec3(0.018, 0.022, 0.010) : river ? vec3(0.018, 0.055, 0.060) : vec3(0.02, 0.09, 0.13)) * skyLevel(sky);
    vec3 color;
    if (!inland && (cameraFlags(scene) & CAMERA_IN_WATER) != 0u) {
        // seen from below: the sky through the waves, total internal reflection beyond ~49 degrees
        vec3 below = -normalize(n - vec3(ripple.x, 0.0, ripple.y) * 0.054 * rippleFade);
        color = waterGlow(reflect(-v, below), SEA_LEVEL, sky);
        vec3 leaving = refract(-v, below, 1.33);
        if (leaving != vec3(0.0)) {
            float through = smoothstep(0.0, 0.35, leaving.y); // grazing light stays in the water

            // the water scatters the sun's image away within some 20 m of depth, a wide faint glow is left
            float sharp = exp(-max(SEA_LEVEL - cameraWorld(scene).y, 0.0) / 6.0);
            vec3 seen = skyColorNoDiscAt(leaving, sky, 0.0);
            seen += (skyColor(leaving, sky) - seen) * sharp * sharp;
            seen += SUN_COLOR * scene.sunDir.w * mix(0.5, 12.0, sharp) * pow(max(dot(leaving, sunDir), 0.0), mix(12.0, 600.0, sharp));
            color = mix(color, seen * 0.9, through);
        }
        outColor = vec4(sceneFog(color, inRelPos, scene), 1.0);
        return;
    }
    vec3 r = reflect(-v, n);
    r.y = abs(r.y) + 1e-3; // wave normals can reflect below the horizon
    r = normalize(r);

    // no ray for a reflection that hardly shows: under foam or straight from above
    bool traced = (cameraFlags(scene) & RENDER_NO_REFLECTIONS) == 0u && fresnel * (1.0 - 0.9 * white) > mix(0.03, 0.10, flood.w);

    // the steep waves of a pool, a rapid or a storm scatter the rays in all directions (4 ms): grey sky, at a pool dark banks.
    // Between the two both are mixed: a choice for every pixel was seen as single light and dark ones
    float pool = smoothstep(0.06, 0.13, broken), rough = smoothstep(0.2, 0.5, rapid);
    float scattered = max(max(pool, rough), smoothstep(0.25, 0.5, sea));
    vec3 reflection = traced && scattered <= 0.0 ? vec3(0.0) : mirroredSky(r, sky);
    if (scattered > 0.0) reflection = mix(reflection, vec3(0.05, 0.08, 0.04) * SKY_AMBIENT, max(pool, 0.7 * rough) * (1.0 - smoothstep(0.12, 0.6, r.y)));
    if (traced && scattered < 1.0) reflection = mix(reflectedRadiance(inRelPos, r, sky), reflection, scattered);

    // sun glint (GGX-ish lobe) gated by the sun's visibility from the water
    vec3 keyDir = KEY_DIR;
    vec3 h = normalize(v + keyDir); // the moon's glitter path at night

    // the ripples that fade with the distance still scatter the light: a wider lobe of the same energy
    float unresolved = smoothstep(40.0, 250.0, length(inRelPos)) * (swamp ? 0.12 : river ? 0.45 : 1.0);

    // near the eye ripples that the mirror image leaves out break the image of the sun into flecks, the rough front of a breaker
    // most of all; where they get too small for the pixels they only widen it
    float glint = 0.0, steep = swamp ? 0.015 : river ? 0.055 + 0.04 * rapid : 0.06 + 0.3 * min(steepness, 0.6), resolved = 1.0 - smoothstep(14.0, 40.0, away);
    if (dot(n, h) > 0.97) {
        vec3 broken = n;
        if (resolved > 0.0) {
            vec2 small = smallRipples(inRelPos.xz + scene.cameraFrac.xz, t) * steep * resolved;
            broken = normalize(n - vec3(small.x, 0.0, small.y));
        }
        float sharpness = 1.0 / mix(1.0 / 4000.0 + 0.5 * steep * steep * (1.0 - resolved), 1.0 / 90.0, unresolved);
        glint = pow(max(dot(broken, h), 0.0), sharpness) * 0.066 * (sharpness + 8.0);
    }
    // shallows: water depth over the terrain -> sediment turbidity, clearer water, shore foam
    float clear = 1.0 - smoothstep(0.0, 7.0, waterDepth);
    vec3 sediment = (swamp ? vec3(0.035, 0.032, 0.018) : river ? vec3(0.06, 0.07, 0.05) : vec3(0.075, 0.085, 0.060)) * skyLevel(sky);
    float stir = 0.6 + 0.4 * swell.z;
    deep = mix(deep, sediment, clear * stir * (swamp ? 0.5 : 0.85));
    if (hot > 0.0) deep = mix(deep, springColor(p.xz, waterDepth) * skyLevel(sky), hot);
    float keyVis = distantShadow(p, keyDir); // clouds and far mountains in front of the sun, at night of the moon
    glint *= fresnel * keyVis * (1.0 - sky.overcast);

    // a shimmer, no dazzling spots
    glint *= mix(0.1, 1.0, unresolved);
    glint /= 1.0 + 1.5 * (1.0 - unresolved) * glint;

    // no glitter in the shadow of cliffs, trees and bridges; the ray is only worth it where it would show. Shadows lie on muddy water, too
    bool shaded = flood.w > 0.1 && fresnel < 0.5 && sky.overcast < 0.7 && length(inRelPos) < 300.0;
    float sunlit = keyVis;
    if (KEY_ON && keyVis > 0.0 && (glint > 0.002 || shaded)) {
        float seen = sunVisibility(inRelPos, vec3(0.0, 1.0, 0.0), keyDir);
        glint *= seen;
        sunlit *= seen;
    }

    // the soil that a flood carries along: brown, and nothing of the ground is seen through it
    vec3 lampLit = vec3(0.02, 0.05, 0.06);
    if (flood.w > 0.0) {
        vec3 soil = MUDDY_WATER * mix(0.73, 1.27, clamp(0.5 + 0.9 * swell.z, 0.0, 1.0));

        // darker than by day, or the lamp would make a glowing sheet of it
        lampLit = mix(lampLit, soil * vec3(0.55, 0.42, 0.26), flood.w);
        deep = mix(deep, soil * skyLevel(sky) * mix(mix(0.28, 1.0, sunlit), 1.0, sky.overcast), flood.w);
    }
    color = mix(deep, reflection, fresnel) + KEY_COLOR * glint;
    color += headlampLight(inRelPos, inRelPos, n, n, v, lampLit, 0.15, vec3(0.02), 0.0);
    float alpha = mix(swamp ? 0.9 : 0.80, 1.0, fresnel);

    // of the bed of the deep sea nothing is seen: it is drawn only up to some distance, which showed as a line in the water
    if (!inland) alpha = mix(alpha, 1.0, smoothstep(12.0, 30.0, waterDepth));
    alpha = mix(alpha, mix(river ? 0.3 : 0.45, alpha, fresnel), (1.0 - smoothstep(0.0, river ? 1.5 : 2.5, waterDepth)) * (swamp ? 0.0 : 1.0));

    // the sheet on the sand: as clear as it is thin, but it mirrors like deep water
    if (afloat < 1.0) {
        float body = mix(0.04, 0.5, smoothstep(0.0, 0.5, waterDepth)), sheer = fresnel + (1.0 - fresnel) * body;
        vec3 film = (color - deep * (1.0 - fresnel) * (1.0 - body)) * smoothstep(0.0, 0.03, waterDepth);
        sheer = mix(sheer * smoothstep(0.0, 0.03, waterDepth), alpha, afloat);
        color = mix(film, color * alpha, afloat) / max(sheer, 0.001);
        alpha = sheer;
    }

    // over a stone it is as clear as over the shore
    alpha *= mix(0.45, 1.0, smoothstep(0.0, STONE_DEPTH, overStone));
    if (flood.w > 0.0) alpha = mix(alpha, 1.0, 0.96 * flood.w * smoothstep(0.02, 0.45, waterDepth));

    // at a cliff the water boils when a wave arrives
    float wall = 0.0;
    if (!inland && still > 1.0 && length(inRelPos) < 700.0) {
        float raised = 0.0;
        int level = surfaceLevel(p.xz);
        [[dont_unroll]] for (int k = 0; k < 6; ++k) {
            float a = 1.0472 * float(k) + 0.4;
            raised += smoothstep(0.5, 10.0, surfaceHeight(p.xz + (4.5 + 7.0 * sea) * vec2(cos(a), sin(a)), level));
        }
        if (raised > 0.0) wall = min(0.6 * raised, 1.0) * (0.35 + 0.65 * exp(-2.5 * fract(breakers)));
    }

    // storm: the crests break, the wind tears the foam into streaks

    // not between the breakers, which have foam of their own, and not on their steep fronts: the patches were drawn out there and stood in the
    // water like fountains, cut off by the crest before them
    float lies = smoothstep(3.0, 12.0, still) * (1.0 - smoothstep(0.1, 0.35, steepness));
    if (sea > 0.0 && lies > 0.0) {
        const vec2 WIND = vec2(0.8, 0.6);
        vec2 q = vec2(dot(p.xz, WIND), dot(p.xz, vec2(-WIND.y, WIND.x)));
        float patches = gradientNoise(vec3(p.xz / 38.0, t * 0.12), 106u) + 0.6 * gradientNoise(vec3(p.xz / 11.0, t * 0.3), 107u);
        float bent = q.y + 1.6 * patches;
        float streaks = gradientNoise(vec3(q.x / 26.0, bent / 2.2, t * 0.06), 108u) + 0.6 * gradientNoise(vec3(q.x / 8.0, bent / 0.7, t * 0.1), 109u);
        float torn = 1.0 - 3.0 * abs(gradientNoise(vec3(p.xz * 0.9, t * 0.25), 113u));
        float crest = smoothstep(0.2, 0.95, inLift / 7.0 + 0.8 * patches);
        white = max(white, sea * lies * max(0.95 * crest * smoothstep(-0.2, 0.7, 0.5 * torn + streaks + 0.7 * crest), 0.3 * smoothstep(0.15, 0.7, streaks + 0.35 * patches + 0.25 * torn - 0.1)));
    }
    if (white > 0.0 || shore.foam > 0.0 || wall > 0.0 || splashed > 0.02) {
        // the white of the breaking waves and of the backwash, torn into laces
        float broad = flowing ? flowValue(p.xz, 0.45, t * 0.10, phase, 80u) : gradientNoise(vec3(p.xz * 0.45, t * 0.10), 80u);
        vec2 bent = p.xz + 0.9 * broad;
        float coarse = flowing ? flowValue(bent, 0.75, t * 0.16, phase, 81u) : gradientNoise(vec3(bent * 0.75, t * 0.16), 81u);
        float thin = flowing ? flowValue(bent, 1.9, 9.0 + t * 0.22, phase, 82u) : gradientNoise(vec3(bent * 1.9, 9.0 + t * 0.22), 82u);
        float web = 1.0 - 2.6 * min(abs(coarse), abs(thin) + 0.06);
        float lace = 0.55 * web + 0.6 * broad;

        // dense at the front, then ever thinner threads
        float foam = smoothstep(0.0, 0.45, 1.35 * shore.foam - 0.72 + 0.75 * lace * (1.0 - 0.6 * shore.foam)) * smoothstep(0.03, 0.2, shore.foam);
        float keyLit = KEY_ON ? 0.8 * max(dot(n, keyDir), 0.0) * keyVis : 0.0;
        if (foam > 0.02 && keyLit > 0.0) keyLit *= sunVisibility(inRelPos, vec3(0.0, 1.0, 0.0), keyDir);

        // the grey sky lights it from all sides
        vec3 foamLight = KEY_COLOR * keyLit + SKY_AMBIENT * (1.0 + 2.5 * sky.overcast);

        // the edge of the water on the beach, in a storm a thick and broken one
        if (!inland && !beach && wall == 0.0) foam = max(foam, 0.9 * mix(1.0, afloat, smoothstep(0.0, 0.15, sheet.line)) * (1.0 - smoothstep(0.02, mix(0.14, 0.7, sea), waterDepth)) * smoothstep(0.0, 0.5, lace));
        if (wall > 0.0) foam = max(foam, 0.9 * smoothstep(0.0, 0.5, wall - 0.62 + 0.8 * lace));

        // foam floats in flakes with water between them; far away only their mean is left
        float flakes = lace + (length(inRelPos) < 60.0 ? 0.35 * gradientNoise(vec3(bent * 5.0, t * 0.3), 114u) : 0.0);
        foam = max(foam, mix(smoothstep(0.0, 0.45, white - 0.5 + 0.65 * flakes), 0.75 * white, smoothstep(120.0, 400.0, length(inRelPos))));

        // near the eye the foam is made of bubbles with the water between them
        if (away < 14.0 && (splashed > 0.02 || foam > 0.02)) {
            float bubbles = 0.0;
            [[dont_unroll]] for (int i = 0; i < (flowing ? 2 : 1); ++i) {
                vec2 drift = flowing ? phase.drift[i] : vec2(0.0);
                bubbles += (flowing ? phase.share[i] : 1.0) * foamBubbles(inRelPos.xz + scene.cameraFrac.xz + 0.9 * broad - drift, t);
            }
            foam *= mix(1.0, smoothstep(-0.45, 0.25, bubbles + 0.5 * foam - 0.35), 1.0 - smoothstep(6.0, 14.0, away));

            // what a leg stirs is hardly wider than one bubble: finer ones, as long as they are larger than a pixel
            float flecks = 0.9 * bubbles, close = 1.0 - smoothstep(4.0, 6.0, away);
            if (splashed > 0.02 && close > 0.0) {
                float fine = chunkNoise(vec3(inRelPos.x + scene.cameraFrac.x, t * 0.025, inRelPos.z + scene.cameraFrac.z), ivec3(scene.cameraChunk.x, 0, scene.cameraChunk.z), ivec3(1600), 223u);
                flecks = mix(flecks, 0.75 * bubbles + 0.45 * fine, close);
            }
            foam = max(foam, 0.7 * smoothstep(0.0, 0.55, splashed - 0.62 + flecks));
        }
        color = mix(color, mix(vec3(0.85, 0.88, 0.9), vec3(0.62, 0.55, 0.43), 0.8 * flood.w) * foamLight, foam * 0.9);
        alpha = mix(alpha, 1.0, foam);
    }

    // the last centimetres are a clear film: the edge follows the ground, not the triangles that the water cuts
    if (!swamp) alpha *= mix(1.0, smoothstep(0.0, mix(0.06, 0.15, sea), waterDepth), afloat);

    // at a stone, too: it has larger triangles, torn by the small bumps that they lack
    if (overStone < 0.15) {
        vec2 at = inRelPos.xz + scene.cameraFrac.xz;
        alpha *= smoothstep(0.0, 0.06, overStone - 0.035 * (0.5 + foamBubbles(at, 0.0)));
    }
    color = sceneFog(color, inRelPos, scene);
    outColor = vec4(color, alpha);
}
