//
// Created by Claude Opus 5.6 on 2026-12-26.
//
// The 2D fields of the world (base height, water, climate) and the shadow of the clouds from textures that follow the
// camera (SurfaceCache, surface_cache.comp, cloud_shadow.comp), instead of evaluating their noise per pixel.
// Includers declare `scene`, include scene_common.glsl and density.glsl, and define SURFACE_BINDING (set 0: heights,
// + 1: climate, + 2: cloud shadow) before including. The chunk meshes keep the exact functions.

#ifndef SURFACE_CACHE_GLSL
#define SURFACE_CACHE_GLSL

const int SURFACE_SIZE = 512;   // SurfaceCache::SIZE: texels per side
const int SURFACE_LEVELS = 11;  // SurfaceCache::LEVELS: texels of 1, 2, 4 .. 1024 m
const float SURFACE_REACH = 240.0; // texels around the camera that are always filled

// the finest levels, where the water is seen to flow (flowAt)
const int FLOW_LEVELS = 4;

// a layer of the climate, only with texels of level 0: the paths of the animals (trailOf)
const int TRAIL_LAYER = 3 * SURFACE_LEVELS;

// the finest levels, where the rivers rise in the rain (flood.comp). SurfaceCache::FLOOD_LEVELS
const int FLOOD_LEVELS = 5;

// behind the paths: what the greatest flood does to a texel (FloodGround), and floodAt. In the heights, behind the levels of the water: those of
// dry weather, and by how much the noise lifts the ground over its base height (groundLift)
const int FLOOD_GROUND_LAYER = TRAIL_LAYER + 1;
const int FLOOD_LAYER = FLOOD_GROUND_LAYER + FLOOD_LEVELS;
const int DRY_LEVEL_LAYER = 2 * SURFACE_LEVELS;
const int LIFT_LAYER = DRY_LEVEL_LAYER + FLOOD_LEVELS;

// weight of the water on land that only a flood covers: a river stands there, but the ground keeps its shape (groundNoise)
const float FLOODED_LAND = 1.0 / 1024.0;

// what floodAt has in dry weather, far below any ground, also that of the deepest hollow
const vec4 DRY_LAND = vec4(0.0, -100.0, 0.0, 0.0);

// m, how far the paths are seen
const float TRAIL_REACH = 230.0;
const int CLOUD_SHADOW_LEVELS = 2;
const float CLOUD_SHADOW_TEXEL[2] = float[](16.0, 128.0); // m, SurfaceCache::CLOUD_TEXEL
const float CLOUD_SHADOW_REACH = 200.0;

// SurfaceCache::RAIN_LAYER: the two layers behind the cloud shadow, wetness and rain around the camera
const int RAIN_LAYER = 2;

// behind them: the height below which mountains beyond the chunks take the sun away, texels of RAIN_TEXEL (distantShadow)
const int FAR_SHADOW_LAYER = 4;

// behind that: how dense the rain hangs under the clouds, seen from afar (rainVeilAt), with its own wider texels (m)
const int RAIN_VEIL_LAYER = 5;
const float RAIN_VEIL_TEXEL = 256.0;

// the last one: how bad the weather is (stormAround), texels of RAIN_VEIL_TEXEL
const int STORM_LAYER = 6;

// added to the first zone of a texel: the water there is a crater lake. Above ZONE_YOUNG and ZONE_SWAMPY
const uint CRATER_TEXEL = 512u;

// m, SurfaceCache::RAIN_TEXEL
const float RAIN_TEXEL = 64.0;
const float RAIN_REACH = 200.0;

// of the values for lava, those of the warm ground beside it
const float HEAT_TEXELS = 0.25;

/** 0 .. 1 of SurfaceSample.lava and .heat in one value: beside the lava only the heat counts, on it the heat is 1. */
float lavaTexel(float lava, float heat) { return lava > 0.0 ? mix(HEAT_TEXELS, 1.0, lava) : HEAT_TEXELS * heat; }

/** x: lava, y: heat of a value of lavaTexel */
vec2 lavaOfTexel(float value) { return clamp(vec2((value - HEAT_TEXELS) / (1.0 - HEAT_TEXELS), value / HEAT_TEXELS), 0.0, 1.0); }

#ifdef SURFACE_BINDING
layout (set = 0, binding = SURFACE_BINDING) uniform sampler2DArray surfaceHeights; // layer 2 l: height, 2 l + 1: water level
layout (set = 0, binding = SURFACE_BINDING + 1) uniform sampler2DArray surfaceClimate; // layer l: temperature, humidity, mountain, water weight (< 0: lavaTexel); SURFACE_LEVELS + l: BiomeZone; 2 SURFACE_LEVELS + l: flow of the rivers, share of the texel under them, 1 in a lake
layout (set = 0, binding = SURFACE_BINDING + 2) uniform sampler2DArray cloudShadowMap; // transmittance, in the plane of cloudShadowPlane

struct SurfaceSample {
    float height;      // baseHeight
    float mountain;
    float temperature; // at sea level: climateTemperatureSea
    float humidity;
    InlandWater water; // kind: WATER_NONE, WATER_CRATER or WATER_RIVER (rivers and all other lakes)
    BiomeZone zone;
    float lava; // 0 .. 1, molten ground

    // 0 .. 1, how far that lava has cooled into black rock
    float cooled;

    // InlandWater.heat
    float heat;
};

/** The finest level that reaches xz. */
int surfaceLevel(vec2 xz) {
    vec2 d = abs(xz - cameraWorld(scene).xz);
    return clamp(int(ceil(log2(max(d.x, d.y) / SURFACE_REACH))), 0, SURFACE_LEVELS - 1);
}

/** Place of xz in the layers of a level: toroidal, texel i at i * texel size. */
vec2 surfaceUV(vec2 xz, int level) { return fract((xz / float(1 << level) + 0.5) / float(SURFACE_SIZE)); }

/** baseHeight alone. */
float surfaceHeight(vec2 xz, int level) { return textureLod(surfaceHeights, vec3(surfaceUV(xz, level), float(2 * level)), 0.0).r; }

/** Slope of the ground (dh/dx, dh/dz) over two texels of a level. */
vec2 groundSlope(vec2 xz, int level) {
    float size = float(1 << level);
    return vec2(surfaceHeight(xz + vec2(size, 0.0), level) - surfaceHeight(xz - vec2(size, 0.0), level),
                surfaceHeight(xz + vec2(0.0, size), level) - surfaceHeight(xz - vec2(0.0, size), level)) / (2.0 * size);
}

/** swampStanding at a point. */
float swampStandingAt(vec2 xz) {
    int level = surfaceLevel(xz);
    float span = max(SWAMP_SPAN, float(1 << level)), base = surfaceHeight(xz, level);
    return swampStanding(length(vec2(surfaceHeight(xz + vec2(span, 0.0), level), surfaceHeight(xz + vec2(0.0, span), level)) - base) / span);
}

/** x: share of the ground at xz under rivers, y: 1 in a lake. */
vec2 riversAndLakes(vec2 xz, int level) {
    return textureLod(surfaceClimate, vec3(surfaceUV(xz, level), float(2 * SURFACE_LEVELS + level)), 0.0).zw;
}

/** m, height of the land around xz without mountains and hills: BiomeZone.level alone, filtered. */
float landLevel(vec2 xz) {
    int level = surfaceLevel(xz);
    return textureLod(surfaceClimate, vec3(surfaceUV(xz, level), float(SURFACE_LEVELS + level)), 0.0).w;
}

/** SurfaceSample.cooled. lava, height: filtered at uv; the layer of the water level holds height - 3 + cooled * lava there. */
float lavaCooling(vec2 uv, int level, float lava, float height) {
    if (lava <= 0.0) return 0.0;
    return clamp((textureLod(surfaceHeights, vec3(uv, float(2 * level + 1)), 0.0).r - height + 3.0) / max(lava, 0.02), 0.0, 1.0);
}

SurfaceSample surfaceAt(vec2 xz, int level) {
    vec2 uv = surfaceUV(xz, level);
    vec4 climate = textureLod(surfaceClimate, vec3(uv, float(level)), 0.0);
    SurfaceSample s;
    s.height = textureLod(surfaceHeights, vec3(uv, float(2 * level)), 0.0).r;
    s.temperature = climate.x;
    s.humidity = climate.y;
    s.mountain = climate.z;
    s.water.weight = max(climate.w, 0.0);
    vec2 molten = lavaOfTexel(-climate.w);
    s.lava = molten.x;
    s.heat = molten.y;
    s.cooled = lavaCooling(uv, level, s.lava, s.height);
    s.water.kind = climate.w > 0.0 ? WATER_RIVER : WATER_NONE;
    s.water.reach = 0.0;

    // flowAt
    s.water.flow = vec2(0.0);
    s.water.level = climate.w > 0.0 ? textureLod(surfaceHeights, vec3(uv, float(2 * level + 1)), 0.0).r : -1e9;

    // not filtered: the biomes are numbers
    ivec2 texel = ivec2(floor(xz / float(1 << level) + 0.5)) & (SURFACE_SIZE - 1);
    vec4 zone = texelFetch(surfaceClimate, ivec3(texel, SURFACE_LEVELS + level), 0);
    s.zone = BiomeZone(uint(zone.x) % CRATER_TEXEL, uint(zone.y), zone.z, zone.w);
    if (uint(zone.x) >= CRATER_TEXEL && s.water.kind != WATER_NONE) s.water.kind = WATER_CRATER;
    return s;
}

SurfaceSample surfaceAt(vec2 xz) { return surfaceAt(xz, surfaceLevel(xz)); }

/** flowAt in a level that reaches xz, below FLOW_LEVELS. */
vec2 flowAt(vec2 xz, int level) { return textureLod(surfaceClimate, vec3(surfaceUV(xz, level), float(2 * SURFACE_LEVELS + level)), 0.0).xy; }

/** m/s, flow of the rivers; 0 beyond some 2 km and in still water. */
vec2 flowAt(vec2 xz) {
    vec2 d = abs(xz - cameraWorld(scene).xz);
    int level = max(int(ceil(log2(max(d.x, d.y) / SURFACE_REACH))), 0);
    if (level >= FLOW_LEVELS) return vec2(0.0);
    return flowAt(xz, level);
}

/**
 * The flood of a river. x: m by which its level (surfaceAt) has risen, y: m above the base height up to which the ground is wet, as the water has
 * been there a short time ago, z: 0 .. 1 whether the place counts as water, also beside the river, w: 0 .. 1 how brown the water is.
 */
vec4 floodAt(vec2 xz, int level) {
    return level < FLOOD_LEVELS ? textureLod(surfaceClimate, vec3(surfaceUV(xz, level), float(FLOOD_LAYER + level)), 0.0) : DRY_LAND;
}

vec4 floodAt(vec2 xz) { return floodAt(xz, surfaceLevel(xz)); }

/** Whether a river or a lake covers xz, also while it is flooded. water: surfaceAt(xz).water */
bool watered(vec2 xz, InlandWater water) {
    return water.kind != WATER_NONE && (water.weight > 0.5 || (water.weight > 0.0 && floodAt(xz).z > 0.5));
}

// m, no point of a path is farther from the nearest texel
const float TRAIL_NEAREST = 1.2;

/**
 * The paths of the animals. x: m to the middle of one, y: 0 .. 1 how bare it is there, z: 0 .. 0.5 short lawn of a warren, up to 1
 * the earth at its holes. Only within SURFACE_REACH.
 */
vec3 trailOf(vec2 xz) {
    vec3 there = vec3(surfaceUV(xz, 0), float(TRAIL_LAYER));
    vec3 at = textureLod(surfaceClimate, there, 0.0).xyz;

    // the sign also jumps where no path is, at the edge of its reach and halfway to the next one: beside a path a texel is always near it
    vec4 texels = abs(textureGather(surfaceClimate, there, 0));
    float least = min(min(texels.x, texels.y), min(texels.z, texels.w));
    if (least > TRAIL_NEAREST) at.x = least;
    return vec3(abs(at.x), at.yz);
}

/** The lowest ground around xz as far as a cliff may hang over it (height: the ground at xz itself). */
float lowestAround(vec2 xz, float height) {
    const float OVERHANG = 24.0;
    for (int k = 0; k < 4; ++k) {
        vec2 side = OVERHANG * (k < 2 ? vec2(float(2 * k - 1), 0.0) : vec2(0.0, float(2 * k - 5)));
        height = min(height, surfaceAt(xz + side).height);
    }
    return height;
}

/** m that the noise moves the ground at p away from its base height: the mesh lies at s.height + groundNoise. s: surfaceAt(p.xz). */
float groundNoise(vec3 p, SurfaceSample s, uint seed) {
    return terrainNoise(p, s.mountain, s.water.weight + s.lava, swampWeight(s.height, swampShare(s.zone)), calmShare(s.zone), seed) / 0.12;
}

/** m, the ground as the mesh has it near a height, a level of the water for example (terrainDensity = 0). s: surfaceAt(xz) */
float groundNear(vec2 xz, SurfaceSample s, float height) { return s.height + groundNoise(vec3(xz.x, height, xz.y), s, worldSeed(scene)); }

/**
 * Depth (m) of the surface point p with normal n below the terrain without caves: about 0 on the surface, the rock
 * cover on cave walls. s: surfaceAt(p.xz).
 * s.height - p.y alone is wrong on cliffs, where the base height rises by tens of metres within the mesh error, and in the
 * mountains, where the noise moves the surface. The base height is therefore also taken reach metres in front of the
 * surface: lower in front of a cliff, unchanged in a cave. water becomes the one in front of a cliff, too (not the
 * river on top of it).
 */
float surfaceDepth(vec3 p, vec3 n, float reach, SurfaceSample s, inout InlandWater water, uint seed) {
    float depth = s.height - p.y;
    if (depth < 4.0) return depth; // the surface for every user: no second lookup
    SurfaceSample front = surfaceAt(p.xz + n.xz * (reach / max(length(n.xz), 0.05)));
    float noise = groundNoise(p, s, seed);
    if (abs(front.height - p.y) < depth) water = front.water;
    depth = min(depth, front.height - p.y);

    // under an overhang the ground in front of the cliff lies farther away than the reach
    if (depth > 4.0 && depth < 900.0) depth = lowestAround(p.xz, p.y + depth) - p.y;
    return depth + noise;
}

/** Reach for surfaceDepth: one and a half voxels of the LOD at this distance from the camera (2 m within 256 m). */
float surfaceReach(float distance) {
    return max(3.0, distance / 64.0);
}

/** Rain around the camera (0 .. 1). x: how wet the last quarter of an hour left open ground, y: what falls now; 0 beyond 13 km. */
vec2 rainAt(vec2 xz) {
    vec2 d = abs(xz - cameraWorld(scene).xz);
    if (max(d.x, d.y) > RAIN_REACH * RAIN_TEXEL) return vec2(0.0);
    vec2 uv = fract((xz / RAIN_TEXEL + 0.5) / float(SURFACE_SIZE));
    return vec2(textureLod(cloudShadowMap, vec3(uv, float(RAIN_LAYER)), 0.0).r,
                textureLod(cloudShadowMap, vec3(uv, float(RAIN_LAYER + 1)), 0.0).r);
}

/** SurfaceSample.humidity alone. */
float humidityAt(vec2 xz) {
    int level = surfaceLevel(xz);
    return textureLod(surfaceClimate, vec3(surfaceUV(xz, level), float(level)), 0.0).y;
}

/** How dense the rain or snow hangs under the clouds, 0 .. 1 in rain, 1.5 in a storm; 0 beyond 51 km. */
float rainVeilAt(vec2 xz) {
    vec2 d = abs(xz - cameraWorld(scene).xz);
    float edge = max(d.x, d.y) / (RAIN_REACH * RAIN_VEIL_TEXEL);
    if (edge > 1.0) return 0.0;
    vec2 uv = fract((xz / RAIN_VEIL_TEXEL + 0.5) / float(SURFACE_SIZE));
    return textureLod(cloudShadowMap, vec3(uv, float(RAIN_VEIL_LAYER)), 0.0).r * smoothstep(1.0, 0.85, edge);
}
#endif // SURFACE_BINDING

#endif
