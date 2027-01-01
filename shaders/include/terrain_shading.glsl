//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// Terrain surface shading, shared by terrain.frag and the water reflections (water.frag).
// The includer declares `scene` (ScenePush push constant) and `tlas` (accelerationStructureEXT) before including,
// and enables GL_EXT_ray_query.
//
// Placeholder materials until the biome material system (M8):
//   surface: altitude / slope / moisture classes; seabed: silt.
//   underground: strata by depth (limestone -> granite -> basalt -> hot rock), emissive crystals, lava pools on cave
//   floors and glowing cracks that grow toward the mantle.
// Lighting: sun with ray-queried soft shadows (TLAS over all resident chunks), sky ambient fading with depth below the
// surface, weak cave ambient + heat glow, attenuation under water. DDGI (M5) replaces the ambient.

#ifndef TERRAIN_SHADING_GLSL
#define TERRAIN_SHADING_GLSL

#include "terrain_common.glsl"
#include "scene_common.glsl"
#include "density.glsl"
#include "climate.glsl"
#include "surface_colors.glsl"
#include "materials.glsl"
#include "clouds.glsl"
#include "lighting.glsl"
#include "cave.glsl"
#include "headlamp.glsl"
#include "underwater.glsl"
#include "rain.glsl"
#include "glints.glsl"
#include "near_water.glsl"
#include "trails.glsl"

int biomeGroundLayer(uint biome) {
    switch (biome) {
        case BIOME_OCEAN:
        case BIOME_COAST:
        case BIOME_CORAL_COAST:
        case BIOME_BLACK_BEACH:
        case BIOME_DUNES:
        case BIOME_DESERT: return MAT_SAND;
        case BIOME_CANYON: return MAT_RED_SAND;
        case BIOME_CONIFEROUS:
        case BIOME_REDWOOD:
        case BIOME_SNOWY_TAIGA: return MAT_FOREST_FLOOR;
        case BIOME_RAINFOREST:
        case BIOME_AUTUMN:
        case BIOME_BIRCH:
        case BIOME_GINKGO:
        case BIOME_DRY_FOREST:
        case BIOME_CLOUD_FOREST:
        case BIOME_BAMBOO: return MAT_LITTER;
        case BIOME_FLOWER_MEADOW:
        case BIOME_HEATH:
        case BIOME_TERRACE_STEPPE:
        case BIOME_MEDITERRANEAN:
        case BIOME_KARST:
        case BIOME_REEDS:
        case BIOME_OASIS:
        case BIOME_SAVANNA:
        case BIOME_TEMPERATE:
        case BIOME_GRASSLAND:
        case BIOME_CHERRY:
        case BIOME_LAVENDER:
        case BIOME_TUNDRA: return MAT_GRASS_GROUND;
        case BIOME_GLACIER:
        case BIOME_ICE_SHELF:
        case BIOME_SNOW: return MAT_SNOW;
        case BIOME_SALT_FLAT:
        case BIOME_HOT_SPRINGS: return MAT_SALT;
        case BIOME_VOLCANIC: return MAT_CINDERS;
        case BIOME_MOSS_TUNDRA:
        case BIOME_MOSS_FOREST:
        case BIOME_TEMPERATE_RAINFOREST:
        case BIOME_PEAT_BOG: return MAT_MOSS;
        case BIOME_SWAMP:
        case BIOME_MANGROVE: return MAT_MUD;
        case BIOME_ALPINE: return MAT_SCREE;
        case BIOME_POLAR_DESERT: return MAT_GRAVEL;
        case BIOME_GRAVEL_DESERT: return MAT_PEBBLES;
        case BIOME_BADLANDS:
        case BIOME_RED_SAVANNA: return MAT_LATERITE;
        case BIOME_BAOBAB:
        case BIOME_CACTUS_DESERT: return MAT_CRACKED;
        default: return MAT_SOIL;
    }
}

int biomeRockLayer(uint biome) {
    switch (biome) {
        case BIOME_CANYON:
        case BIOME_BADLANDS:
        case BIOME_TERRACE_STEPPE:
        case BIOME_RED_SAVANNA: return MAT_BEDDED_ROCK;
        case BIOME_DESERT:
        case BIOME_DUNES:
        case BIOME_OASIS:
        case BIOME_CACTUS_DESERT:
        case BIOME_GRAVEL_DESERT:
        case BIOME_BAOBAB:
        case BIOME_SAVANNA: return MAT_SANDSTONE;
        case BIOME_VOLCANIC:
        case BIOME_BLACK_BEACH: return MAT_LAVA_ROCK;
        case BIOME_KARST:
        case BIOME_CORAL_COAST:
        case BIOME_MEDITERRANEAN: return MAT_LIMESTONE;
        case BIOME_MOSS_FOREST:
        case BIOME_CLOUD_FOREST:
        case BIOME_RAINFOREST:
        case BIOME_TEMPERATE_RAINFOREST: return MAT_MOSSY_ROCK;
        default: return MAT_ROCK;
    }
}

bool sandy(uint biome) {
    int layer = biomeGroundLayer(biome);
    return layer == MAT_SAND || layer == MAT_RED_SAND;
}

#ifdef FOOTPRINT_BINDING
#include "footprints.glsl"
#endif
#ifdef SHADE_BINDING
#include "mammal_shades.glsl"
#endif

// how far away the ground has a relief of its own (m)
const float RELIEF_DISTANCE = 16.0;

// the rock of the caves, cave: caveShares there
vec3 strataAlbedo(vec3 p, CaveShares cave) {
    float y = -p.y + 300.0 * gradientNoise(p / 900.0, 51u); // wavy layer boundaries
    float speck = gradientNoise(p * 1.7, 52u) * 0.5 + 0.5;
    float layers = gradientNoise(vec3(p.x / 40.0, p.y / 1.5, p.z / 40.0), 53u) * 0.5 + 0.5; // thin bedding planes
    vec3 limestone = mix(vec3(0.36, 0.34, 0.30), vec3(0.44, 0.41, 0.36), layers);
    vec3 granite = mix(vec3(0.40, 0.33, 0.31), vec3(0.50, 0.44, 0.41), smoothstep(0.55, 0.75, speck));
    vec3 basalt = mix(vec3(0.018, 0.017, 0.018), vec3(0.036, 0.034, 0.035), speck);
    vec3 hot = mix(vec3(0.08, 0.05, 0.045), vec3(0.14, 0.08, 0.06), speck);
    vec3 a = mix(limestone, granite, smoothstep(1200.0, 1800.0, y));
    a = mix(a, basalt, smoothstep(5600.0, 6400.0, y));

    // the biomes with a rock of their own; halls, mushrooms and crystals stand in the one of their depth
    float own = cave.granite + cave.basalt + cave.lava + cave.ice;
    vec3 blueIce = mix(vec3(0.24, 0.50, 0.66), vec3(0.50, 0.74, 0.86), layers);
    a = a * (1.0 - own) + granite * cave.granite + basalt * cave.basalt + hot * cave.lava + blueIce * cave.ice;
    a *= 1.0 - 0.45 * cave.crystal;

    // the seams that were followed: rusty iron, green copper, black coal, pale quartz, one kind in each mine
    if (cave.mine > 0.0) {
        uint kind = (mineAt(p.xz, worldSeed(scene)).dice >> 9) & 3u;
        vec3 ore = kind == 0u ? vec3(0.34, 0.13, 0.055) : kind == 1u ? vec3(0.07, 0.30, 0.22) : kind == 2u ? vec3(0.022, 0.021, 0.024) : vec3(0.72, 0.68, 0.60);
        float seam = abs(gradientNoise(p / vec3(13.0, 7.0, 13.0), 216u) + 0.22 * gradientNoise(p / 1.9, 217u));
        a = mix(a * mix(1.0, 0.72, cave.mine), ore * (0.75 + 0.5 * speck), cave.mine * (1.0 - smoothstep(0.03, 0.10, seam)));
    }

    // rust and dark deposits of the water that seeps out
    float seep = gradientNoise(p / vec3(2.6, 5.0, 2.6), 174u) + 0.5 * gradientNoise(p / vec3(0.7, 1.6, 0.7), 175u);
    vec3 stain = mix(vec3(1.0), vec3(1.02, 0.86, 0.70), smoothstep(0.05, 0.55, seep)) * (1.0 - 0.45 * smoothstep(0.10, 0.55, -seep));
    a *= mix(stain, vec3(1.0), 0.8 * max(max(cave.ice, cave.lava), 0.8 * cave.basalt));
    return mix(a, hot, smoothstep(10600.0, 11400.0, y));
}

// Radius of the light source as seen from the ground (radians). The real sun has 0.0047; the leaves that cast the shadows
// are bigger here than real ones, a bigger sun takes the hard edges of their gaps away in the same way.
const float KEY_LIGHT_RADIUS = 0.014;

/**
 * Direction to a random point of the sun's (moon's) disc, another one in every block of 2x2 pixels, evenly spread over the four of
 * them and the frames (R2 sequence): TAA averages the hard shadows to a penumbra as wide as the distance to what casts it demands.
 */
vec3 keyLightSample(vec3 lightDir) {
    uvec2 pixel = uvec2(gl_FragCoord.xy);
    vec2 block = vec2(pixel >> 1u);
    float k = mod(floor(scene.cameraFrac.w * 60.0), 1024.0) * 4.0 + float((pixel.x & 1u) + 2u * (pixel.y & 1u));
    float radius = KEY_LIGHT_RADIUS * sqrt(fract(interleavedGradientNoise(block + 31.5, 0.0) + k * 0.7548777));
    float angle = 6.2831853 * fract(interleavedGradientNoise(block.yx + 71.5, 0.0) + k * 0.5698403);
    vec3 side = normalize(cross(lightDir, abs(lightDir.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
    return normalize(lightDir + radius * (cos(angle) * side + sin(angle) * cross(lightDir, side)));
}

// For the alpha of the picture, set by sunVisibility: 1.1, and in a shadow 1.5 .. 2, the more the wider its soft edge is there. taa.frag
// smooths that edge. What moves without telling the TAA (water, animals) writes 1 instead
float shadowAlpha = 1.1;

// 1 lit, 0 shadowed (see keyLightSample for the soft edges). TLAS space = relative to the camera's LOD-0 chunk origin (relPos + cameraFrac): small numbers.
// over: m, up to there the terrain casts no shadow on what lies over its folds
float sunVisibility(vec3 relPos, vec3 n, vec3 sunDir, float over) {
    const float PIXEL = 0.001;
    float dist = length(relPos);
    // float precision of km-scale positions plus the shading normal / facet mismatch on coarse LODs
    vec3 origin = relPos + scene.cameraFrac.xyz + n * (0.03 + dist * 2e-4) + sunDir * (0.02 + dist * 1e-4);
    rayQueryEXT query;
    rayQueryInitializeEXT(query, tlas, gl_RayFlagsTerminateOnFirstHitEXT | (over > 0.0 ? gl_RayFlagsNoOpaqueEXT : gl_RayFlagsOpaqueEXT), 0xFF, origin, 0.0,
                          keyLightSample(sunDir), 40000.0);
    while (rayQueryProceedEXT(query)) {
        bool plant = over > 0.0 && uint(rayQueryGetIntersectionInstanceCustomIndexEXT(query, false)) >= VEGETATION_INSTANCE_BIT;
        if (over > 0.0 && (plant || rayQueryGetIntersectionTEXT(query, false) > over)) rayQueryConfirmIntersectionEXT(query);
    }
    if (rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionNoneEXT) return 1.0;

    // pixels across the penumbra of what is in front of the light
    float wide = 2.0 * KEY_LIGHT_RADIUS * rayQueryGetIntersectionTEXT(query, true) / (PIXEL * dist + 1e-4);
    shadowAlpha = 1.5 + 0.5 * smoothstep(1.5, 4.0, wide);
    return 0.0;
}

float sunVisibility(vec3 relPos, vec3 n, vec3 sunDir) { return sunVisibility(relPos, n, sunDir, 0.0); }

/**
 * What a puddle mirrors along dir: the sky, or the dark side of the plants and slopes around it in the haze of their distance.
 * open: 0 .. 1, how much of the light of the sky reaches that place, under dense crowns little.
 */
vec3 mirroredWorld(vec3 relPos, vec3 n, vec3 dir, float open) {
    vec3 origin = relPos + scene.cameraFrac.xyz + n * (0.03 + length(relPos) * 2e-4);
    rayQueryEXT query;
    rayQueryInitializeEXT(query, tlas, gl_RayFlagsOpaqueEXT, 0xFF, origin, 0.0, dir, 6000.0);
    while (rayQueryProceedEXT(query)) {
    }
    if (rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionNoneEXT) return skyColorNoDiscAt(dir, SKY_LIGHT, 0.0) * deckShade(SKY_LIGHT);
    const vec3 SHADE = vec3(0.036, 0.055, 0.025);
    float t = rayQueryGetIntersectionTEXT(query, true);
    return sceneFog(SHADE * open * (KEY_COLOR * 0.05 + SKY_AMBIENT), dir * t, scene);
}

/**
 * Temperature for the ice on inland water of this level: below LAKE_FREEZES it is closed. Hot springs are warmer, and over the
 * rapids of a river ice has gaps until they freeze, too.
 */
float iceTemperature(vec2 xz, SurfaceSample column, float level) {
    float airT = column.temperature - 0.0065 * level;
    if (airT >= LAKE_FREEZES || column.water.kind == WATER_CRATER) return airT;
    return airT + mix(11.0, SPRING_WARMTH * smoothstep(0.35, 0.65, volcanicShare(column.zone)), riversAndLakes(xz, surfaceLevel(xz)).y);
}

// Lit colour of a terrain point before fog. relPos: camera-relative position, n: unit normal.
// dpdx / dpdy: screen derivatives of relPos (textures); textured = false for secondary rays (reflections): means only.
// Also returns whether the camera-in-rock view applies (then the colour is final).
vec3 shadeTerrainEx(vec3 relPos, vec3 n, vec3 dpdx, vec3 dpdy, bool textured, out bool final) {
    final = false;
    if ((cameraFlags(scene) & CAMERA_IN_ROCK) != 0u) {
        final = true;
        return vec3(0.0);
    }
    vec3 inRelPos = relPos;
    vec3 p = relPos + cameraWorld(scene);
    uint seed = worldSeed(scene);
    float t = scene.cameraFrac.w;
    SurfaceSample column = surfaceAt(p.xz);
    InlandWater inland = column.water;

    // from above closed ice hides the bed of a lake; the dark colour is seen in the pool of a waterfall alone, which stays open
    if (textured && inland.weight > 0.5 && inland.level > max(p.y + 0.5, SEA_LEVEL) && p.y > column.height - 3.0 && cameraWorld(scene).y > inland.level &&
        iceTemperature(p.xz, column, inland.level) < LAKE_FREEZES) return vec3(0.02, 0.05, 0.06) * skyLevel(scene);
    float depth = surfaceDepth(p, n, surfaceReach(length(relPos)), column, inland, seed);
    float underground = smoothstep(6.0, 18.0, depth);

    // the noise digs hollows beside a river that lie below its level. Water is drawn in them only up to a weight of 0.5, and far away only
    // where the base height is lower (water.frag). The others are damp at their rim and dry at their bottom
    if (depth < 4.0 && inland.level > p.y) {
        vec4 flood = inland.kind != WATER_NONE ? floodAt(p.xz) : DRY_LAND;

        // from above nothing of the ground is seen through the mud of a flood (water.frag). No flood at the walls of a waterfall
        if (textured && (cameraFlags(scene) & CAMERA_IN_WATER) == 0u && flood.w > 0.97 && flood.x > 0.05 && inland.level - p.y > 0.7 && inland.level - column.height > 0.3) {
            return vec3(0.040, 0.033, 0.020) * (SKY_AMBIENT + 0.3 * KEY_COLOR);
        }

        // a river in flood covers the land beside it, too
        if (flood.z > 0.5) inland.weight = 1.0;
        float drawn = inland.weight > 0.5 ? 1.0 - smoothstep(200.0, 300.0, length(relPos)) : 0.0;
        float dryLevel = p.y - min(inland.level - p.y, 0.4);
        inland.level = mix(dryLevel, inland.level, max(drawn, smoothstep(0.0, 0.3, inland.level - column.height)));
    }
    CaveShares cave = NO_CAVE;
    if (depth > 4.0) cave = caveShares(p, depth, caveSurroundings(column.temperature, column.humidity, column.zone, column.height), seed);
    Melt melt;
    vec3 e = emission(p, relPos + scene.cameraFrac.xyz, n, depth, t, cave, melt);
    float lava = depth < 6.0 ? openLavaCover(p, n, column.lava) : 0.0;
    if (lava > 0.0) {
        e = mix(e, openLavaGlow(p, n, column.cooled, t, length(relPos), melt.height), lava);
        melt.cover = lava;
    }

    // slope of the skin of the lava along the picture
    vec2 meltSlope = textured ? vec2(dFdx(melt.height), dFdy(melt.height)) : vec2(0.0);

    vec3 geomN = n;
    float slope = 1.0 - clamp(n.y, 0.0, 1.0);
    float relDistance = length(relPos);

    // how fast the slope changes (1 / m)
    float bends = textured ? max(abs(dFdx(n.y)) / max(length(dpdx), 1e-4), abs(dFdy(n.y)) / max(length(dpdy), 1e-4)) : 0.0;

    // ---- material weights: biome ground (two nearest biomes), slope rock, snow, litter / silt ----
    bool deep = underground >= 1.0; // bare strata: every surface material below has weight 0
    BiomeSample bs = BiomeSample(BIOME_OCEAN, BIOME_OCEAN, 0.0, 0.0, 0.0);
    vec3 tint0 = vec3(0.0);
    vec3 tint1 = vec3(0.0);
    float melted = 0.0;
    if (!deep) {
        melted = meltedShare(p, column.heat, relDistance * PIXEL);

        // no snow under water
        if (inland.weight > 0.5 && inland.level > p.y) melted = 1.0;

        // the triangles of the ground are so large that the border of bare rock and snow, which follows its slope (scree in biomeSample),
        // is dead straight: torn by some decimetres, where the slope changes slowly as well as at a fold. Only there, the noise costs time
        float torn = 0.0, reach = 0.035 + 0.6 * min(bends, 0.3);
        if (textured && relDistance < 60.0 && column.temperature - 0.0065 * p.y < 4.0 && abs(n.y - 0.93) < 0.03 + 0.7 * reach) {
            vec3 chunkPos = relPos + scene.cameraFrac.xyz;
            float ragged = 0.0;
            [[dont_unroll]] for (int k = 0; k < 2; ++k) ragged += (k == 0 ? 1.0 : 0.4) * chunkNoise(chunkPos, scene.cameraChunk.xyz, ivec3(k == 0 ? 96 : 384), 242u + uint(k));
            torn = ragged * reach * (1.0 - smoothstep(40.0, 60.0, relDistance));
        }
        bs = meltedGround(biomeSample(p.y, n.y + torn, column.temperature, column.humidity, column.zone, column.water), melted);
        GroundNoise noise = groundNoise(p, relDistance);
        tint0 = biomeGround(bs.primary, noise, relDistance);
        tint1 = biomeGround(bs.secondary, noise, relDistance);
    }
    int layer0 = biomeGroundLayer(bs.primary);
    int layer1 = biomeGroundLayer(bs.secondary);
    float blend = bs.blend;
    if (layer1 == layer0) { // same texture: blend the tints, free the slot
        tint0 = mix(tint0, tint1, blend);
        blend = 0.0;
    }
    // far forests: where tree placement ends (~700 m) the ground stands in for the canopy
    float cover = deep ? 0.0 : mix(TREE_COVER[bs.primary], TREE_COVER[bs.secondary], bs.blend);
    float canopyFar = smoothstep(560.0, 820.0, relDistance) * cover * smoothstep(3.0, 6.0, p.y) * (1.0 - smoothstep(0.35, 0.6, slope));
    vec3 canopy = vec3(0.0);
    if (canopyFar > 0.0) {
        canopy = mix(canopyColor(bs.primary), canopyColor(bs.secondary), bs.blend) *
                 (0.75 + 0.5 * (gradientNoise(vec3(p.xz / 18.0, 4.2), 106u) * 0.5 + 0.5));
    }

    vec3 silt = mix(vec3(0.24, 0.22, 0.18), vec3(0.12, 0.12, 0.13), smoothstep(200.0, 4000.0, -p.y));
    float siltW = 1.0 - smoothstep(-12.0, -4.0, p.y);
    tint0 = mix(tint0, silt, siltW);
    tint1 = mix(tint1, silt, siltW);

    // dew or white rime of the night
    float fall = deep ? 0.0 : rimeFall(normalize(scene.sunDir.xyz)) * (1.0 - siltW) * (1.0 - stormWetness(scene));
    if (fall > 0.0) {
        if (!sandy(bs.primary)) tint0 = rimed(tint0, bs, cover, fall, rimeClouds(stormLevel(scene)));
        if (!sandy(bs.secondary)) tint1 = rimed(tint1, bs, cover, fall, rimeClouds(stormLevel(scene)));
    }
    float strataW = smoothstep(4.0, 10.0, depth);
    float rockW = max(smoothstep(0.35, 0.55, slope) * smoothstep(-30.0, -10.0, p.y), strataW);
    // alpine: bare rock shows through the thin soil on any slope
    rockW = max(rockW, (bs.primary == BIOME_ALPINE ? 0.35 : 0.0) * smoothstep(0.1, 0.3, slope));
    // rock colour: banded / blotchy at the 2 - 20 m scale (beds, weathering), warmer or cooler per outcrop
    vec3 rockTint = vec3(0.0);
    if (deep) {
        rockTint = strataAlbedo(p, cave);
    } else if (rockW > 0.0) {
        rockTint = rockColor(p, slope, bs, relDistance * PIXEL);
        if (strataW > 0.0) rockTint = mix(rockTint, strataAlbedo(p, cave), strataW);
    }
    // snow, and the share of blue ice in it
    float extreme = extremeAltitude(p.y);
    vec2 snow = strataW < 1.0 ? snowOnGround(p, slope, bs, relDistance * PIXEL, melted) : vec2(0.0);
    float snowCover = snow.x * (1.0 - strataW) * (1.0 - melt.cover);
    float ice = snow.y;
    // leaf litter patches under broadleaf / mixed tree cover (near the camera, where trees stand)
    float litter = (layer0 != MAT_LITTER ? cover : 0.0) * (1.0 - siltW) * (1.0 - snowCover);
    if (litter > 0.0) litter *= smoothstep(0.0, 0.35, gradientNoise(vec3(p.xz / 7.0, 9.1), 107u));

    // trodden paths and the earth at burrows: bare soil in the place of the litter, which feet carry away; not seen in mirrors
    float bare = 0.0;
#ifdef FOOTPRINT_BINDING
    if (!deep && textured && relDistance < TRAIL_REACH) {
        vec3 trail = trailOf(p.xz);
        trail.yz *= trailShare(bs, geomN.y) * (1.0 - siltW) * (1.0 - snowCover) * (1.0 - smoothstep(0.75 * TRAIL_REACH, TRAIL_REACH, relDistance));
        if (max(trail.y, trail.z) > 0.0) litter *= (1.0 - smoothstep(0.004, 0.02, trail.y) * smoothstep(1.4, 0.7, trail.x)) * (1.0 - smoothstep(0.1, 0.4, trail.z));

        // fallen leaves lie loose: the fewer animals walk the more of them are left, down to single ones
        bool leafy = layer0 == MAT_LITTER || layer1 == MAT_LITTER;

        // nothing to do beside the middle of a path and away from the holes
        float worn = trail.y * (1.0 - 5.0 * trail.x * trail.x), core = smoothstep(0.02, leafy ? 0.30 : 0.12, max(worn, trail.z - 0.5));
        if (core > 0.0) {
            // grass comes in from the sides, in tufts of 0.7 m and of 15 cm: where fewer animals walk only patches are bare
            vec3 local = vec3(relPos.x + scene.cameraFrac.x, 3.3, relPos.z + scene.cameraFrac.z);
            ivec3 chunk = ivec3(scene.cameraChunk.x, 0, scene.cameraChunk.z);
            float tufts = 0.0;
            [[dont_unroll]] for (int i = 0; i < (relDistance < 60.0 ? 2 : 1); ++i) {
                int cells = i == 0 ? 96 : 448;
                vec3 place = local * vec3(float(cells) / 64.0, 1.0, float(cells) / 64.0), cell = floor(place);
                float share = i == 0 ? 1.0 : 0.5 * (1.0 - smoothstep(25.0, 60.0, relDistance));
                tufts += share * gradientNoise(ivec3(cell) + chunk * cells, place - cell, 236u + uint(i));
            }
            float free = worn + 0.85 * tufts;

            // about as much earth as leaves over a wide range: then the height of each leaf decides, and single ones are left
            free = leafy ? mix(0.34, 0.68, smoothstep(-0.3, 1.5, free)) : smoothstep(0.12, 0.62, free);
            bare = core * max(free, smoothstep(0.55, 0.95, trail.z + 0.5 * tufts) * step(0.51, trail.z));
        }
    }
#endif

    // where two biomes meet the rock of both lies side by side
    bool foreign = bs.blend > 0.0 && gradientNoise(p / 5.0, 210u) * 0.7 + 0.5 < bs.blend;
    int rockLayer = biomeRockLayer(foreign ? bs.secondary : bs.primary);
    ivec4 layers = ivec4(layer0, layer1, rockLayer, snowCover > 0.0 ? MAT_SNOW : (bare > 0.0 ? MAT_SOIL : MAT_LITTER));
    float ground = (1.0 - rockW) * (1.0 - snowCover);

    // the fourth material: leaves, or the earth of a path, never both
    float lies = max(0.8 * litter, 0.92 * bare);
    vec4 weights = vec4(ground * (1.0 - blend) * (1.0 - lies), ground * blend * (1.0 - lies), rockW,
                        snowCover > 0.0 ? snowCover * (1.0 - rockW * 0.5) : ground * lies);
    float mossy = 0.0; // share of the moss in the caves
    if (deep && melt.cover > 0.99) {
        // nothing of the rock is left to see
        weights = vec4(0.0, 0.0, 1.0, 0.0);
    } else if (deep) {
        // on the bare rock: moss on what faces up, and black lava or the rubble of the granite
        float lying = smoothstep(0.35, 0.75, n.y);
        float moss = cave.mushroom * smoothstep(-0.35, 0.05, gradientNoise(p / 7.0, 165u) + 0.6 * lying - 0.25);
        float rubble = max(cave.granite, cave.mine) * lying * smoothstep(-0.05, 0.25, gradientNoise(p / 11.0, 166u));
        bool molten = cave.lava > rubble;
        mossy = moss;
        layers.xyz = ivec3(MAT_MOSS, molten ? MAT_LAVA_ROCK : MAT_GRAVEL,
                           cave.basalt > 0.5 ? MAT_LAVA_ROCK : (cave.granite + cave.mine > 0.5 ? MAT_ROCK : MAT_LIMESTONE));
        weights = vec4(moss, molten ? cave.lava : rubble, 0.0, 0.0);
        weights.z = max(1.0 - weights.x - weights.y, 0.0);
        tint0 = mix(vec3(0.10, 0.17, 0.06), vec3(0.17, 0.20, 0.07), gradientNoise(p / 2.3, 167u) * 0.5 + 0.5);
        tint1 = molten ? vec3(0.085, 0.066, 0.060) : rockTint * 0.85;
    }
    // fallen leaves take on something of the ground they lie on
    vec4 lying = snowCover > 0.0 ? vec4(0.88, 0.90, 0.94, 1.0) : vec4(mix(bare > 0.0 ? vec3(0.150, 0.118, 0.084) : vec3(0.085, 0.060, 0.030), tint0, bare > 0.0 ? 0.25 : 0.45), 1.0);
    if (fall > 0.0 && lies > 0.0 && snowCover <= 0.0) lying.rgb = mix(lying.rgb, RIME_ALBEDO, rimeOnLeaves(bs, cover, fall, rimeClouds(stormLevel(scene))));
    vec4 tints[4] = vec4[4](vec4(tint0, 1.0), vec4(tint1, 1.0), vec4(rockTint, 1.0), lying);
    float texDetail = textured && melt.cover <= 0.99 ? 1.0 - smoothstep(160.0, 260.0, relDistance) : 0.0;
    vec3 chunkPos = relPos + scene.cameraFrac.xyz;

    // near the eye the ground really has the relief of its strongest material: hidden parts, shadows of single stones
    vec3 texturePos = chunkPos;
    float grainLight = 1.0;
    float nearby = textured && melt.cover <= 0.99 ? 1.0 - smoothstep(RELIEF_DISTANCE * 0.6, RELIEF_DISTANCE, relDistance) : 0.0;
    if (nearby > 0.0) {
        int strongest = 0;
        for (int l = 1; l < 4; ++l) if (weights[l] > weights[strongest]) strongest = l;
        float share = weights[strongest] / max(dot(weights, vec4(1.0)), 1e-5);
        Relief relief = reliefOf(layers[strongest], chunkPos, n, dpdx, dpdy, scene.cameraChunk.xyz, nearby * smoothstep(0.45, 0.7, share), true);
        if (relief.depth > 0.001) {
            float height;
            texturePos = reliefPoint(relief, chunkPos, n, -relPos / max(relDistance, 1e-3), height);
            if (KEY_ON) grainLight = mix(1.0, reliefShadow(relief, texturePos, height, n, KEY_DIR), nearby);
        }
    }
    Surface surf = triplanarMaterials(texturePos, n, dpdx, dpdy, scene.cameraChunk.xyz, layers, weights, tints, texDetail, true);
    float roughness = surf.roughness;

    // the ledges and cracks of far rock faces: the same scan, 8 times larger
    float crag = textured && !deep ? rockW * (1.0 - snowCover) * smoothstep(50.0, 160.0, relDistance) * (1.0 - smoothstep(2500.0, 4000.0, relDistance)) : 0.0;
    if (crag > 0.0) {
        const int LARGER = 8;
        vec4 untinted[4] = vec4[4](vec4(1.0), vec4(0.0), vec4(0.0), vec4(0.0));
        Surface far = triplanarMaterials((chunkPos + 64.0 * vec3(scene.cameraChunk.xyz & (LARGER - 1))) / float(LARGER), n,
                                         dpdx / float(LARGER), dpdy / float(LARGER), scene.cameraChunk.xyz >> 3,
                                         ivec4(rockLayer, 0, 0, 0), vec4(1.0, 0.0, 0.0, 0.0), untinted, 1.0, true);
        surf.albedo *= mix(vec3(1.0), far.albedo * mix(1.0, far.ao, 0.5), 0.8 * crag);
        surf.normal = normalize(mix(surf.normal, far.normal, crag));
    }
    vec3 albedo = mix(surf.albedo, canopy, canopyFar);

    // farther away the 2 m tiles would show as a grid: uneven ground from a noise that never repeats
    float plain = textured ? smoothstep(160.0, 260.0, relDistance) * (1.0 - canopyFar) : 0.0;
    if (plain > 0.0) albedo *= 1.0 + plain * (0.22 * gradientNoise(p / 9.0, 186u) * (1.0 - smoothstep(900.0, 2200.0, relDistance)) + 0.22 * gradientNoise(p / 35.0, 187u));

    // between the crowns of far_trees.vert, which end at 5.4 km, one looks into the shade
    albedo *= mix(1.0, mix(0.4, 0.62, smoothstep(4300.0, 5400.0, relDistance)), min(1.5 * canopyFar, 1.0));
    // weathering on exposed rock (surface only): moss on ledges and shaded faces in humid climates, dark water
    // streaks running down steep faces
    if (rockW > 0.05 && strataW < 0.5 && relDistance < 900.0) {
        float humid = clamp(bs.humidity, 0.0, 1.0);
        float ledge = smoothstep(0.35, 0.8, n.y);
        float mossNoise = smoothstep(0.1, 0.55, gradientNoise(p * 0.45, 110u) * 0.5 + 0.5 + 0.25 * ledge);
        float moss = rockW * humid * smoothstep(-4.0, 6.0, bs.temperature) * mossNoise * mix(0.25, 1.0, ledge);
        float streak = smoothstep(0.55, 0.85, gradientNoise(vec3(p.x * 0.9, p.y * 0.04, p.z * 0.9), 111u) * 0.5 + 0.5) *
                       smoothstep(0.5, 0.15, abs(n.y)) * rockW;
        albedo *= 1.0 - 0.45 * streak;
        vec3 mossColor = mix(vec3(0.10, 0.17, 0.05), vec3(0.20, 0.24, 0.08), gradientNoise(p * 1.7, 112u) * 0.5 + 0.5);
        albedo = mix(albedo, mossColor, clamp(moss, 0.0, 0.85));
        roughness = mix(roughness, 0.95, moss);
    }
    n = surf.normal;
    float cavity = 1.0;
    if (textured && underground < 1.0) { // rock is rugged, soil uneven, beaches almost smooth, snow wind-blown
        // smooth faces between broken ones
        float broken = rockW > 0.0 ? smoothstep(-0.35, 0.3, gradientNoise(p / vec3(28.0, 17.0, 28.0), 155u)) : 0.0;

        // no deep dents on a steep hillside, away from the sun they would be black
        float soft = 0.22 - 0.17 * smoothstep(0.08, 0.25, slope);
        float steepness = mix(mix(soft, 0.10, siltW), mix(0.14, 0.50, broken), rockW) * (1.0 - underground);
        float snowy = snowCover * (1.0 - 0.5 * rockW);
        if (snowy < 1.0) {
            n = surfaceRelief(chunkPos, scene.cameraChunk.xyz, n, steepness * (1.0 - snowy), rockW, relDistance, cavity);
        }
        if (snowy > 0.0) {
            // fresh snow lies soft, the hard one of the heights is carved into ridges, ice is polished
            float carved = mix(0.11, 0.34, extreme) * (1.0 - 0.8 * ice);
            n = snowRelief(chunkPos, scene.cameraChunk.xyz, n, carved * snowy * (1.0 - underground), relDistance, cavity);
            albedo = mix(albedo, vec3(0.42, 0.62, 0.74), ice * snowy * 0.75);
            roughness = mix(roughness, 0.18, ice * snowy);
        }
        albedo *= mix(1.0, cavity, 0.5);
    }
    if (underground > 0.0) {
        float broken = cave.granite + cave.basalt;
        if (textured) {
            // washed out limestone, granite broken along its joints, columns of basalt, ice that the air has polished
            float washed = underground * (1.0 - max(cave.granite, cave.mine) - 0.65 * cave.basalt) * (1.0 - 0.6 * cave.ice) * (1.0 - 0.6 * mossy) * (1.0 - melt.cover);
            if (washed > 0.02) n = normalize(mix(n, caveRoughness(chunkPos, scene.cameraChunk.xyz, n, relDistance, cavity), washed));
            float hewn = max(cave.granite, cave.mine);
            if (hewn > 0.02) {
                n = surfaceRelief(chunkPos, scene.cameraChunk.xyz, n, 0.5 * hewn * underground, 1.0, relDistance, cavity);
            }
            n = basaltColumns(chunkPos, scene.cameraChunk.xyz, n, geomN, cave.basalt * underground, relDistance, albedo, cavity);
            float porous = underground * max(cave.basalt, 0.7 * cave.lava) * (1.0 - melt.cover);
            if (porous > 0.02) n = vesicles(chunkPos, scene.cameraChunk.xyz, n, porous, relDistance, albedo, cavity);
        }

        // the hot rock is dry, granite and basalt let little water through, in the ice it is frozen
        float wetness = caveWetness(p, seed) * (1.0 - heatAt(p.y)) * underground * (1.0 - 0.6 * broken) * (1.0 - cave.lava) * (1.0 - cave.ice);

        // moss soaks it up
        wetness *= 1.0 - 0.9 * mossy;
        if (cave.ice > 0.0) {
            // snow blown in and rime on what faces up, clear ice on the walls
            float rime = smoothstep(0.55, 0.85, geomN.y) * smoothstep(-0.2, 0.2, gradientNoise(p / 5.0, 168u));
            albedo = mix(albedo, vec3(0.80, 0.86, 0.90), 0.8 * rime * cave.ice * underground);
            roughness = mix(roughness, mix(0.16, 0.8, rime), cave.ice * underground);
        }
        caveSurface(p, geomN, wetness, albedo, n, roughness);
        cavity = mix(1.0, cavity, underground);
        albedo *= mix(1.0, cavity, 0.5); // grooves stay darker under the headlamp, too
    }

    // lava: a tough black skin with a dull shine, wrinkled where it is dragged along
    if (melt.cover > 0.0) {
        vec3 r1 = cross(dpdy, geomN);
        vec3 r2 = cross(geomN, dpdx);
        float det = dot(dpdx, r1);
        vec3 slopes = textured && abs(det) > 1e-9 ? (r1 * meltSlope.x + r2 * meltSlope.y) / det : vec3(0.0);
        slopes *= min(1.0, 0.9 / max(length(slopes), 1e-3));
        n = normalize(mix(n, geomN - slopes, melt.cover));
        float cooled = lava > 0.0 ? column.cooled : 0.0;
        albedo = mix(albedo, mix(vec3(0.008, 0.007, 0.007), vec3(0.022, 0.020, 0.020), cooled), melt.cover);
        roughness = mix(roughness, mix(0.52, 0.8, cooled), melt.cover);
    }
    // wet ground: swamps, shorelines, seabed near the surface. Soil draws the water in and turns dark, a film that shines
    // stands on it only just above the water and on level ground of the swamps, in patches
    float bog = swampy(bs);
    if (bog > 0.0) {
        float stays = swampStandingAt(p.xz);

        // the scan of the mud is of wet mud
        roughness = mix(roughness, max(roughness, 0.85), bog * (1.0 - stays));
        bog *= stays;
    }
#ifdef FOOTPRINT_BINDING
    vec3 shore = shoreDampness(p, chunkPos, relDistance, ShoreTrace(uintBitsToFloat(printHeader.y), uintBitsToFloat(printHeader.z), uintBitsToFloat(printHeader.w)));
#else
    vec3 shore = shoreDampness(p, chunkPos, relDistance, shoreTraceNow(stormLevel(scene)));
#endif
    float film = shore.y;

    // darkest as long as the sand is still full of the water of the last wave
    float wet = max(bog, 1.3 * shore.x * (1.0 + 0.4 * exp(-shore.z / 45.0)));
    if (bog > 0.0) film = max(film, bog * swampFilm(p, geomN.y));
    if (inland.kind != WATER_NONE) {
        // river / lake banks. The slope below a waterfall lies under the level of the river above it, too, but is dry
        float above = p.y - inland.level;
        float bank = inland.weight > 0.5 ? 1.0 : smoothstep(-2.5, -1.0, above);
        film = max(film, bank * (1.0 - smoothstep(0.05, 0.4, above)));
        wet = max(wet, bank * (1.0 - smoothstep(0.15, 1.1, above)));
    }

    // what a flood has covered stays wet and muddy up to the line that the water had reached, longer than the rain wets the land
    float wetLine = inland.kind != WATER_NONE && geomN.y > 0.3 ? floodAt(p.xz).y : DRY_LAND.y;
    if (wetLine > DRY_LAND.y) {
        float silted = 1.0 - smoothstep(-0.06, 0.10, p.y - column.height - wetLine + 0.07 * gradientNoise(vec3(p.xz / 1.3, 6.1), 224u));
        wet = max(wet, 1.5 * silted);

        // mud does not shine
        film *= 1.0 - 0.9 * silted * ground;
        albedo = mix(albedo, vec3(0.052, 0.040, 0.026), silted * ground * (0.45 + 0.35 * gradientNoise(vec3(p.xz / 3.1, 8.3), 225u)));
    }

    // rain: open ground facing the sky turns wet (snowfall leaves it as it is)
    vec2 rain = vec2(0.0);
    if (underground < 1.0 && bs.temperature > 0.0) rain = rainAt(p.xz) * (1.0 - underground) * smoothstep(0.0, 1.0, bs.temperature);
    float rainWet = 0.7 * (1.0 - melt.cover) * smoothstep(0.3, 0.8, geomN.y) * rain.x;

    // standing water in the hollows; sand lets it seep away
    float pool = 0.0;
    if (textured && rain.x > 0.0 && relDistance < 160.0) {
        float seepage = mix(sandy(bs.primary) ? 1.0 : 0.0, sandy(bs.secondary) ? 1.0 : 0.0, bs.blend);
        pool = puddle(p, geomN.y, rain.x * (1.0 - seepage) * (1.0 - melt.cover)) * (1.0 - smoothstep(110.0, 160.0, relDistance));
    }
    wet *= 1.0 - underground;
    albedo *= (1.0 - 0.35 * wet) * (1.0 - 0.5 * rainWet);
    roughness = mix(roughness, 0.25, film * (1.0 - underground) * 0.8);

    // rain: damp soil, a film on the rock, not mirror-like (no sky glare under the canopy); puddles below
    roughness = min(roughness, mix(1.0, mix(0.8, 0.5, rockW), rainWet));
    vec3 poolNormal = vec3(0.0, 1.0, 0.0);
    if (pool > 0.0) {
        // soaked soil
        albedo *= mix(1.0, 0.6, pool);

        // water ends in a line, also where the ground falls to it so slowly that the soil around it is soaked far and wide.
        // In this branch the slope costs nothing on dry land (0.4 ms else); at its rim it may be wrong, hence the limit
        float across = min(fwidth(pool) * (0.5 + 0.02 / max(relDistance * PIXEL, 0.002)), 0.499);
        pool = smoothstep(0.5 - across, 0.5 + across, pool);
        vec2 ripples = relDistance < 25.0 && rain.y > 0.0 ? rainRipples(p.xz, t, rain.y) * (1.0 - smoothstep(15.0, 25.0, relDistance)) : vec2(0.0);
        poolNormal = normalize(vec3(-ripples.x, 1.0, -ripples.y));
        n = normalize(mix(n, poolNormal, pool));
        roughness = mix(roughness, 0.08, pool);
        cavity = mix(cavity, 1.0, pool);
    }

    float trodden = 1.0;
#ifdef FOOTPRINT_BINDING
    // steps in snow, sand and wet soil
    if (printHeader.x > 0u && relDistance < 45.0 && geomN.y > 0.6 && underground <= 0.0 && melt.cover <= 0.0) {
        float sand = (sandy(bs.primary) ? 1.0 - bs.blend : 0.0) + (sandy(bs.secondary) ? bs.blend : 0.0);
        float mud = max(max(wet, rainWet) * (1.0 - sand), 0.0) * (1.0 - pool);
        float soil = (1.0 - rockW) * (1.0 - snowCover);

        // m, on a path the loose earth takes them, too
        float deep = 0.10 * snowCover * (1.0 - 0.9 * ice) * (1.0 - rockW) + soil * (0.030 * sand + 0.022 * max(mud, 0.5 * bare));
        if (deep > 0.004) {
            // snow and rain fill them, the sea washes them away
            float life = mix(snowCover > 0.5 ? 1500.0 : 600.0, 240.0, stormLevel(scene));
            Pressed pressed = footprintAt(scene.cameraChunk.xz * int(CHUNK_SIZE0), chunkPos.xz, snowCover > 0.5 ? 0.016 : mix(0.010, 0.020, sand),
                                          life, shore.z, deep, KEY_DIR, t);
            float seen = 1.0 - smoothstep(25.0, 45.0, relDistance);
            n = normalize(n - vec3(pressed.slope.x, 0.0, pressed.slope.y) * deep * seen);
            float hollow = max(pressed.depth, 0.0) * seen;
            cavity *= 1.0 - (snowCover > 0.5 ? 0.3 : 0.4) * hollow;

            // snow lets some light through its walls
            trodden = mix(1.0, snowCover > 0.5 ? mix(1.0, pressed.light, 0.6) : pressed.light, seen);

            // pressed snow is blue in its depth, below dry sand lies damp one, the soil is squeezed out dark
            albedo *= mix(vec3(1.0), snowCover > 0.5 ? vec3(0.86, 0.91, 0.97) : vec3(0.72), hollow);
            roughness = mix(roughness, mix(roughness, 0.45, mud * soil), hollow);
        }
    }
#endif

    // Light below the ice of a lake: dim, and a trace of `underground` keeps the waves away. Only values that are there already: one more
    // over the ray queries below costs a fifth of the time of all terrain
    if (inland.weight > 0.5 && inland.level > p.y && bs.temperature < LAKE_FREEZES && underground <= 0.0) {
        float lid = iceLight(snowOnIce(p.xz, bs.temperature));
        trodden = lid;
        cavity *= lid;
        underground = 1e-4;

        // the ice scatters the sun: nothing shines
        roughness = 1.0;
    }

    if (textured) n = visibleNormal(n, -relPos / max(relDistance, 1e-3));

    vec3 sunDir = KEY_DIR; // the moon at night
    float day = daylight(normalize(scene.sunDir.xyz));
    float facing = smoothstep(-0.05, 0.1, dot(geomN, sunDir));
    float ndl = max(dot(n, sunDir), 0.0) * facing;
    float visibility = mix(grainLight, 1.0, max(melt.cover, pool)) * trodden;
    // trace only where the sun could contribute (facing it, not deep under water, sun up)
    if (ndl > 0.0 && KEY_ON && (underground > 0.0 || p.y > SEA_LEVEL - 80.0) &&
        (cameraFlags(scene) & RENDER_NO_SHADOWS) == 0u) {
        visibility *= sunVisibility(inRelPos, geomN, sunDir);
    }
    if (visibility * ndl > 0.0) visibility *= distantShadow(p, sunDir);
#ifdef SHADE_BINDING
    if (shadeHeader.y > 0u && relDistance < 120.0 && underground <= 0.0) {
        float near;
        visibility *= mammalShadow(scene.cameraChunk.xyz, chunkPos, sunDir, near);
        cavity *= near;
    }
#endif

    // the water over this point. Dry are hollows beside a river, which lie below its level, too, and the rock behind a waterfall
    float waterLevel = SEA_LEVEL;
    if (inland.kind != WATER_NONE && inland.weight > 0.5 && inland.level > max(p.y, SEA_LEVEL)) {
        waterLevel = max(mix(p.y, inland.level, smoothstep(0.4, 0.7, geomN.y)), SEA_LEVEL);
    }

    // light absorbed on the way down through it; caves are sealed from the water
    vec3 waterAbsorb = mix(waterAbsorption(waterLevel - p.y), vec3(1.0), underground);
    if (textured && visibility * ndl > 0.0 && underground <= 0.0) {
        if (p.y < waterLevel) visibility *= mix(caustics(p, waterLevel, sunDir, t, relDistance) * rippleLight(chunkPos, waterLevel - p.y, sunDir, relDistance), 0.25, waterMud(scene));
    }
    vec3 surfaceAmbient = ambientIrradiance(inRelPos, n, geomN, underground) * waterAbsorb;
    // the mantle lava sea lights the cavern ceiling from below
    vec3 lavaBounce = vec3(1.0, 0.30, 0.08) * 0.6 * smoothstep(14300.0, 14900.0, -p.y) * (0.5 - 0.5 * n.y);
    float exposed = surf.ao * (textured ? rtAmbientOcclusion(inRelPos, geomN, relDistance) : 1.0);
    float ao = exposed * cavity;
    vec3 ambient = surfaceAmbient * ao + lavaBounce;
    // without shadow rays nothing tells whether the light gets into a cave: only the depth does
    float open = (cameraFlags(scene) & RENDER_NO_SHADOWS) != 0u ? 1.0 - underground : 1.0;
    vec3 sunLight = KEY_COLOR * waterAbsorb * visibility * open;
    vec3 v = -relPos / max(relDistance, 1e-3);

    // between water and stone hardly any light is thrown back
    float f0 = mix(snowCover > 0.5 ? 0.02 : 0.04, 0.004, smoothstep(0.0, 0.2, waterLevel - p.y) * (1.0 - underground));
    vec3 color = albedo * (sunLight * roughDiffuse(n, v, sunDir) * facing + ambient) + e;
    if ((cameraFlags(scene) & RENDER_DEBUG_GI) != 0u) return vec3(0.5) * ambient; // indirect light only
    color += sunLight * ggxSpecular(n, v, sunDir, roughness, vec3(f0), grazingReflectance(roughness)) * facing;
    if (textured && snowCover > 0.5 && underground <= 0.0) {
        // of the sun, the moon or the lamp, whatever is brightest there
        vec3 glint = sunLight * ndl, toward = sunDir, toLamp;
        float lampDistance;
        vec3 lamp = headlampBeam(inRelPos, toLamp, lampDistance) * max(dot(n, toLamp), 0.0);
        if (lamp.g > glint.g) {
            glint = lamp;
            toward = toLamp;
        }
        if (glint.g > 0.0) color += glint * (1.0 - ice) * glints(chunkPos, scene.cameraChunk.xyz, n, normalize(v + toward), relDistance * PIXEL, SPARKLE_SNOW);
    }
    color += headlampLight(inRelPos, inRelPos, n, geomN, v, albedo, roughness, vec3(f0), underground * exposed) * waterAbsorb;
    // sky reflection on wet / smooth ground
    if (roughness < 0.6) {
        vec3 r = reflect(-v, n);
        vec3 env = reflectedAmbient(inRelPos, r, underground) * waterAbsorb;
        color += env * envBrdfApprox(vec3(f0), roughness, max(dot(n, v), 1e-3)) * ao * (1.0 - smoothstep(0.35, 0.6, roughness)) * (1.0 - pool);
    }
    if (pool > 0.0) {
        vec3 r = reflect(-v, poolNormal);
        r = normalize(vec3(r.x, abs(r.y) + 0.02, r.z));
        float fresnel = 0.02 + 0.98 * pow(1.0 - max(dot(poolNormal, v), 0.0), 5.0);
        const vec3 LUMA = vec3(0.2126, 0.7152, 0.0722);
        float shaded = min(dot(surfaceAmbient, LUMA) / max(dot(SKY_AMBIENT, LUMA), 1e-5), 1.0);
        color = mix(color, mirroredWorld(inRelPos, geomN, r, shaded), fresnel * pool);
    }

    if (depth < 12.0) {
        color = submergedView(color, inRelPos, p, waterAbsorb, scene);
    }
    return color;
}

vec3 shadeTerrain(vec3 relPos, vec3 n, out bool final) {
    return shadeTerrainEx(relPos, n, vec3(0.0), vec3(0.0), false, final);
}

#endif
