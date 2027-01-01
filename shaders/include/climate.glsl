//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// Climate and biomes: GPU mirror of src/terrain/Climate.hpp (keep in sync), plus per-biome ground and grass data.
// Requires density.glsl (fbm), which includes the table of the biomes (biome_table.glsl).

#ifndef CLIMATE_GLSL
#define CLIMATE_GLSL

struct BiomeSample {
    uint primary;
    uint secondary;
    float blend;       // weight of the secondary (0 .. 0.5)
    float temperature;
    float humidity;
};

/** The biomes of the zones at one point. level: as from climateTemperatureSea there. */
BiomeZone zoneAt(vec2 xz, float level, uint seed) {
    ZoneWeights zones = zoneWeights(xz, seed);
    vec3 weights = zones.weights;
    uvec3 biomes = uvec3(0u);
    [[dont_unroll]] for (int i = 0; i < 3; ++i) {
        if (weights[i] > 0.0) biomes[i] = zoneBiome(zones.centres[i], seed);
        for (int k = 0; k < i; ++k) { // neighbours of one kind are one zone
            if (weights[i] > 0.0 && weights[k] > 0.0 && biomes[i] == biomes[k]) {
                weights[k] += weights[i];
                weights[i] = 0.0;
            }
        }
    }
    int a = weights.y > weights.x ? 1 : 0;
    if (weights.z > weights[a]) a = 2;
    int b = a == 0 ? 1 : 0;
    if (a != 2 && weights.z > weights[b]) b = 2;
    if (weights[b] <= 0.0) return BiomeZone(biomes[a], biomes[a], 0.0, level);
    return BiomeZone(biomes[a], biomes[b], weights[b] / (weights[a] + weights[b]), level);
}

/** Lays another biome with a weight (0 .. 1) over a sample; the stronger of the two shares stays visible. */
void overlayBiome(inout BiomeSample s, uint biome, float weight) {
    if (weight >= 0.5) {
        s.secondary = s.primary;
        s.primary = biome;
        s.blend = 1.0 - weight;
    } else if (weight > s.blend) {
        s.secondary = biome;
        s.blend = weight;
    }
}

/**
 * Lays a third biome over a sample that shows two: of the three shares the two largest stay, less the third one, so that nothing jumps
 * where two of them change places.
 */
void overlayThird(inout BiomeSample s, uint biome, float weight) {
    if (s.blend <= 0.0 || weight <= 0.0 || biome == s.primary || biome == s.secondary) {
        overlayBiome(s, biome, weight);
        return;
    }
    float first = (1.0 - weight) * (1.0 - s.blend), second = (1.0 - weight) * s.blend;
    float least = min(weight, second), middle = max(min(weight, first), second);
    if (weight > second) s.secondary = weight > first ? s.primary : biome;
    if (weight > first) s.primary = biome;
    s.blend = (middle - least) / max(max(weight, first) + middle - 2.0 * least, 1e-5);
}

uint zoneKind(uint zone) { return zone % ZONE_YOUNG; }

/** Share of the zones with a flag (ZONE_YOUNG or ZONE_SWAMPY). */
float flagShare(BiomeZone zone, uint flag) {
    return ((zone.first & flag) != 0u ? 1.0 - zone.blend : 0.0) + ((zone.second & flag) != 0u ? zone.blend : 0.0);
}

// m, the coast has become the open sea there
const float DEEP_WATER = 40.0;

/** The kind of the coast: ice shelves, mangroves, coral sand or black sand; they change over about 1 km. */
BiomeSample coastSample(float temperatureSea, float hum, BiomeZone zone) {
    BiomeSample s = BiomeSample(BIOME_COAST, BIOME_COAST, 0.0, temperatureSea, hum);
    float warm = smoothstep(21.8, 22.2, temperatureSea);
    float wet = smoothstep(0.59, 0.61, hum);
    overlayBiome(s, BIOME_MANGROVE, warm * wet);
    overlayBiome(s, BIOME_CORAL_COAST, warm * (1.0 - wet));
    overlayBiome(s, BIOME_BLACK_BEACH, flagShare(zone, ZONE_YOUNG));
    overlayBiome(s, BIOME_ICE_SHELF, smoothstep(-6.8, -7.2, temperatureSea));
    return s;
}

/** Share of the zones with volcanoes: hot springs, warm lakes. */
float volcanicShare(BiomeZone zone) {
    return (zoneKind(zone.first) == BIOME_VOLCANIC ? 1.0 - zone.blend : 0.0) + (zoneKind(zone.second) == BIOME_VOLCANIC ? zone.blend : 0.0);
}

/** The kind of the banks of rivers and lakes; secondary: with its share. BIOME_COAST: nothing special there. */
BiomeSample shoreSample(float temperature, float hum, BiomeZone zone) {
    BiomeSample s = BiomeSample(BIOME_COAST, BIOME_COAST, 0.0, temperature, hum);
    overlayBiome(s, BIOME_REEDS, smoothstep(4.8, 5.2, temperature) * smoothstep(22.2, 21.8, temperature) * smoothstep(0.44, 0.46, hum));
    overlayBiome(s, BIOME_OASIS, smoothstep(20.8, 21.2, temperature) * smoothstep(0.19, 0.17, hum));
    overlayBiome(s, BIOME_HOT_SPRINGS, volcanicShare(zone));
    return s;
}

bool rockyZone(uint biome) { return biome == BIOME_VOLCANIC || biome == BIOME_KARST || biome == BIOME_CANYON; }

/**
 * water: river or lake there. The biome of the zone; in the mountains, 400 - 900 m above the land around them (higher in the
 * zones of volcanoes and rocks), the biome of the climate at that height. The rules (ocean, coasts, banks, alpine, swamp,
 * extreme) follow the ground: the strongest is laid over it.
 */
BiomeSample biomeSample(float height, float upY, float temperatureSea, float hum, BiomeZone zone, InlandWater water) {
    float tEff = temperatureSea - 0.0065 * max(height, 0.0);
    BiomeSample s = BiomeSample(zoneKind(zone.first), zoneKind(zone.second), zone.blend, tEff, hum);

    float raised = 1300.0 * ((rockyZone(s.primary) ? 1.0 - s.blend : 0.0) + (rockyZone(s.secondary) ? s.blend : 0.0));
    float mountain = smoothstep(400.0, 900.0, height - zone.level - raised);
    if (mountain > 0.0) {
        BiomePair belt = biomeOf(tEff, hum, 0.0);
        overlayBiome(s, belt.first, mountain);
        if (mountain >= 0.5 && belt.blend > s.blend) {
            s.secondary = belt.second;
            s.blend = belt.blend;
        }
    }

    uint rule = BIOME_OCEAN;
    float w = 0.0;
    BiomeSample edge = BiomeSample(BIOME_COAST, BIOME_COAST, 0.0, tEff, hum);
    if (height < 8.0) edge = coastSample(temperatureSea, hum, zone);

    // corals and beaches end where the light does; beyond that all seas are alike
    overlayBiome(edge, BIOME_OCEAN, 1.0 - smoothstep(-DEEP_WATER, -0.5 * DEEP_WATER, height));

    // mangroves reach farther inland than sand
    float tidal = edge.primary == BIOME_MANGROVE ? 4.0 * (1.0 - edge.blend) : 0.0;
    float c = 1.0 - smoothstep(1.5 + tidal, 3.5 + tidal, height);
    if (c > w) { w = c; rule = edge.primary; }

    // cliffs, and between the tree line and the lasting snow all slopes of a mountain: scree and bare rock
    float scree = mountain * (1.0 - smoothstep(1.0, 4.0, tEff)) * smoothstep(-12.0, -8.0, tEff) * (1.0 - smoothstep(0.90, 0.96, upY));
    c = max(1.0 - smoothstep(0.5, 0.62, upY), scree) * smoothstep(15.0, 30.0, height);
    if (c > w) { w = c; rule = BIOME_ALPINE; }
    c = swampWeight(height, swampShare(zone)) * swampFlat(upY);
    bool peat = zoneKind((zone.first & ZONE_SWAMPY) != 0u ? zone.first : zone.second) == BIOME_PEAT_BOG;
    if (c > w) { w = c; rule = peat ? BIOME_PEAT_BOG : BIOME_SWAMP; }

    // in a crater the shore is of the same ash as the ground
    bool ash = water.kind == WATER_CRATER || water.kind == WATER_LAVA;
    if (water.weight > 0.15 && !ash && height > 3.0) {
        BiomeSample bank = shoreSample(tEff, hum, zone);
        c = smoothstep(0.15, 0.5, water.weight) * (1.0 - smoothstep(8.0, 14.0, height - water.level)) * (1.0 - bank.blend);
        if (bank.primary != BIOME_COAST && c > w) { w = c; rule = bank.primary; }
    }
    c = smoothstep(7800.0, 8200.0, height);
    if (c > w) { w = c; rule = BIOME_EXTREME; }
    overlayThird(s, rule, w);

    // along the coast one kind of beach turns into the other
    if (rule == edge.primary && w >= 0.5 && edge.blend > s.blend) {
        s.secondary = edge.secondary;
        s.blend = edge.blend;
    }
    return s;
}

BiomeSample biomeSample(vec2 xz, float height, float upY, InlandWater water, uint seed) {
    float level;
    float temperatureSea = climateTemperatureSea(xz, seed, level);
    return biomeSample(height, upY, temperatureSea, climateHumidity(xz, seed), zoneAt(xz, level, seed), water);
}

// ---------------- grass (per biome) ----------------
// tufts per m^2 at full density (generation density; the cull pass thins with distance)
const float GRASS_DENSITY[50] = float[50](
    0.0, 4.0, 30.0, 30.0, 0.6, 14.0, 40.0, 16.0, 9.0, 30.0, 7.0, 0.0, 0.0, 9.0, 26.0, 0.8, 2.5, 34.0, 0.0, 0.3, 16.0, 2.0,
    18.0, 12.0, 20.0, 7.0, 42.0, 34.0, 14.0, 30.0, 0.0, 0.2, 0.0, 1.4, 12.0, 26.0, 17.0, 14.0, 24.0, 24.0, 0.5, 18.0, 2.0,
    0.0, 2.0, 2.0, 0.8, 34.0, 26.0, 0.4);
// typical tuft height (m)
const float GRASS_HEIGHT[50] = float[50](
    0.0, 0.32, 0.75, 0.7, 0.28, 0.38, 0.55, 0.8, 0.3, 0.24, 0.2, 0.0, 0.0, 0.36, 0.34, 0.26, 0.4, 0.62, 0.0, 0.14, 0.2, 0.2,
    0.4, 0.5, 0.5, 0.3, 0.42, 0.32, 0.3, 0.45, 0.0, 0.2, 0.0, 0.3, 0.32, 0.55, 0.6, 0.45, 0.6, 0.34, 0.25, 0.5, 0.3, 0.0,
    0.3, 0.3, 0.3, 1.3, 0.5, 0.2);
// tree cover seen from afar (0 .. 1): the ground turns into canopy where tree placement ends
const float TREE_COVER[50] = float[50](
    0.0, 0.08, 1.0, 0.12, 0.02, 0.9, 0.03, 0.55, 0.9, 0.06, 0.03, 0.0, 0.0, 0.85, 0.55, 0.01, 0.95, 0.03, 0.0, 0.0, 0.02,
    0.8, 0.8, 0.95, 0.95, 0.9, 0.02, 0.02, 0.85, 0.02, 0.0, 0.0, 0.0, 0.05, 0.25, 0.1, 0.12, 0.8, 1.0, 0.03, 0.0, 0.6, 0.01,
    0.0, 0.7, 0.1, 0.0, 0.05, 0.3, 0.0);
// trees per m^2 (src/terrain/BiomeTable.hpp BIOME_VEGETATION.trees), for the impostors in the distance
const float TREE_DENSITY[50] = float[50](
    0.0, 1.0 / 700.0, 1.0 / 55.0, 1.0 / 650.0, 1.0 / 1400.0, 1.0 / 85.0, 1.0 / 2200.0, 1.0 / 150.0, 1.0 / 70.0, 1.0 / 900.0,
    1.0 / 1600.0, 0.0, 0.0, 1.0 / 80.0, 1.0 / 140.0, 1.0 / 1500.0, 1.0 / 26.0, 1.0 / 2000.0, 0.0, 0.0, 1.0 / 2500.0,
    1.0 / 75.0, 1.0 / 70.0, 1.0 / 190.0, 1.0 / 75.0, 1.0 / 95.0, 1.0 / 2600.0, 1.0 / 2600.0, 1.0 / 95.0, 1.0 / 2800.0, 0.0,
    0.0, 0.0, 1.0 / 190.0, 1.0 / 260.0, 1.0 / 520.0, 1.0 / 520.0, 1.0 / 80.0, 1.0 / 55.0, 1.0 / 1500.0, 0.0, 1.0 / 130.0,
    1.0 / 1800.0, 0.0, 1.0 / 38.0, 1.0 / 420.0, 0.0, 1.0 / 1500.0, 1.0 / 95.0, 0.0);

const uint GRASS_SEA = 11u; // tuft variant, also in grass.vert
const uint GRASS_LAVENDER = 12u;
const uint GRASS_HEATHER = 13u;
const uint GRASS_COTTON = 14u;

/**
 * Grass tuft variants (GrassField / generateGrassTuft): 0-3 meadow (fresh, deep, dry, olive), 4 savanna (tall,
 * golden), 5 tundra (short, brown-olive), 6 reed, 7 fern, 8-10 flowering, 11 seagrass, 12 lavender,
 * 13 heather, 14 cotton grass. r: uniform random in [0, 1).
 */
uint grassVariant(uint biome, float r) {
    switch (biome) {
        case BIOME_RAINFOREST: return r < 0.6 ? 7u : (r < 0.85 ? 1u : 3u);
        case BIOME_SAVANNA: return r < 0.8 ? 4u : 2u;
        case BIOME_DESERT:
        case BIOME_BADLANDS: return 4u;
        case BIOME_AUTUMN: return r < 0.25 ? 7u : (r < 0.65 ? 2u : 3u);
        case BIOME_CHERRY: return r < 0.7 ? 0u : 1u;
        case BIOME_BAMBOO: return r < 0.6 ? 7u : 1u;
        case BIOME_LAVENDER: return r < 0.85 ? GRASS_LAVENDER : 2u;
        case BIOME_TEMPERATE: return r < 0.35 ? 7u : uint(r * 40.0) % 4u;
        case BIOME_SWAMP: return r < 0.65 ? 6u : (r < 0.85 ? 1u : 3u);
        case BIOME_CONIFEROUS: return r < 0.45 ? 7u : (r < 0.8 ? 1u : 3u);
        case BIOME_TUNDRA: return r < 0.75 ? 5u : 3u;
        case BIOME_ALPINE: return r < 0.6 ? 5u : 3u;
        case BIOME_COAST:
        case BIOME_CORAL_COAST:
        case BIOME_BLACK_BEACH: return r < 0.6 ? 4u : 3u;
        case BIOME_MOSS_TUNDRA: return r < 0.55 ? 5u : (r < 0.8 ? 3u : GRASS_COTTON);
        case BIOME_PEAT_BOG: return r < 0.40 ? GRASS_COTTON : (r < 0.75 ? 5u : 3u);
        case BIOME_HEATH: return r < 0.72 ? GRASS_HEATHER : (r < 0.88 ? 5u : 3u);
        case BIOME_BIRCH: return r < 0.25 ? 7u : (r < 0.7 ? 0u : 3u);
        case BIOME_REDWOOD:
        case BIOME_TEMPERATE_RAINFOREST:
        case BIOME_CLOUD_FOREST: return r < 0.8 ? 7u : 1u;
        case BIOME_MOSS_FOREST: return r < 0.6 ? 7u : 0u;
        case BIOME_KARST: return r < 0.45 ? 7u : 1u;
        case BIOME_FLOWER_MEADOW: return r < 0.5 ? uint(r * 80.0) % 4u : 8u + uint(r * 60.0) % 3u;
        case BIOME_GINKGO: return r < 0.6 ? 2u : 3u;
        case BIOME_TERRACE_STEPPE: return r < 0.6 ? 2u : (r < 0.8 ? 4u : 3u);
        case BIOME_BAOBAB:
        case BIOME_RED_SAVANNA: return r < 0.85 ? 4u : 2u;
        case BIOME_CACTUS_DESERT:
        case BIOME_CANYON:
        case BIOME_GRAVEL_DESERT: return 4u;
        case BIOME_MEDITERRANEAN: return r < 0.7 ? 2u : (r < 0.85 ? 3u : GRASS_LAVENDER);
        case BIOME_DRY_FOREST: return r < 0.7 ? 2u : 4u;
        case BIOME_POLAR_DESERT:
        case BIOME_SNOWY_TAIGA:
        case BIOME_VOLCANIC:
        case BIOME_HOT_SPRINGS: return 5u;
        case BIOME_MANGROVE: return 1u;
        case BIOME_REEDS: return r < 0.85 ? 6u : 1u;
        case BIOME_OASIS: return r < 0.35 ? 6u : (r < 0.8 ? 0u : 1u);
        default: return uint(r * 40.0) % 4u;
    }
}

// ---------------- ground ----------------
vec3 canopyColor(uint biome) {
    if (biome == BIOME_CONIFEROUS) return vec3(0.045, 0.085, 0.045);
    if (biome == BIOME_RAINFOREST) return vec3(0.05, 0.11, 0.035);
    if (biome == BIOME_AUTUMN) return vec3(0.23, 0.095, 0.025);
    if (biome == BIOME_CHERRY) return vec3(0.46, 0.33, 0.35);
    if (biome == BIOME_BAMBOO) return vec3(0.12, 0.17, 0.045);
    if (biome == BIOME_SNOWY_TAIGA) return vec3(0.16, 0.175, 0.185);
    if (biome == BIOME_BIRCH) return vec3(0.12, 0.17, 0.05);
    if (biome == BIOME_REDWOOD || biome == BIOME_TEMPERATE_RAINFOREST) return vec3(0.045, 0.085, 0.035);
    if (biome == BIOME_MOSS_FOREST) return vec3(0.075, 0.13, 0.03);
    if (biome == BIOME_GINKGO) return vec3(0.33, 0.24, 0.03);
    if (biome == BIOME_MEDITERRANEAN) return vec3(0.10, 0.12, 0.06);
    if (biome == BIOME_DRY_FOREST) return vec3(0.13, 0.14, 0.05);
    if (biome == BIOME_CLOUD_FOREST || biome == BIOME_KARST) return vec3(0.05, 0.11, 0.045);
    if (biome == BIOME_MANGROVE) return vec3(0.055, 0.115, 0.035);
    return vec3(0.10, 0.15, 0.045);
}

/** Share of a biome in the rock at a point; the cliffs count as alpine, beside the biome of the zone. */
float groundShare(BiomeSample s, uint biome) {
    if (s.primary == biome) return s.secondary == BIOME_ALPINE ? 1.0 : 1.0 - s.blend;
    if (s.secondary != biome) return 0.0;
    return s.primary == BIOME_ALPINE ? 1.0 : s.blend;
}

/**
 * Share of the ground under snow, 0 .. 1: climate::snow_cover, as snowOnGround in surface_colors.glsl has it on level ground. p: on the
 * ground (world), heat: SurfaceSample.heat
 */
float snowCoverAt(BiomeSample there, vec3 p, float heat) {
    float cover = max(1.0 - smoothstep(-11.0, -6.0, there.temperature), 0.92 * groundShare(there, BIOME_SNOWY_TAIGA));
    if (cover <= 0.0) return 0.0;
    float volcanic = groundShare(there, BIOME_VOLCANIC), dry = groundShare(there, BIOME_POLAR_DESERT);
    if (volcanic > 0.0) cover *= 1.0 - volcanic * mix(0.75, 1.0, smoothstep(0.35, 0.65, gradientNoise(vec3(p.xz / 26.0, 9.8), 162u) * 0.5 + 0.5));
    if (dry > 0.0) cover *= 1.0 - dry * smoothstep(-0.30, 0.05, gradientNoise(vec3(p.xz / 34.0, 8.3), 158u) + 0.4 * gradientNoise(vec3(p.xz / 7.0, 8.7), 159u));
    return cover * (1.0 - 0.6 * smoothstep(4000.0, 6000.0, p.y)) * (1.0 - smoothstep(0.10, 0.45, heat));
}

/**
 * Snow that lies on the trees and the stones of a place, 0 .. 1: climate::snow_load. The ground shows the material that is ahead of
 * the others (triplanarMaterials), so that a third of snow is hardly seen on it: then these carry hardly any either. up: height of the
 * normal of the ground
 */
float snowLoad(BiomeSample there, vec3 p, float up, float heat) {
    float cover = snowCoverAt(there, p, heat), rock = smoothstep(0.35, 0.55, 1.0 - up);
    float ahead = cover * (1.0 - 0.5 * rock) - max((1.0 - cover) * (1.0 - rock) * max(1.0 - there.blend, there.blend), rock);
    return cover * smoothstep(-0.5, 0.2, ahead);
}

/** Share of the ground with the red beds. */
float badlandsWeight(BiomeSample s) { return max(groundShare(s, BIOME_BADLANDS), groundShare(s, BIOME_CANYON)); }

/** How green a colour is, 0 .. 1: 0 for straw, soil and flowers. */
float greenness(vec3 color) { return smoothstep(0.0, 0.3, (color.g - color.r) / max(color.g, 1e-3)); }

/**
 * Light that grass of a colour reflects. The colours of the tufts and the meadows name a hue: green blades reflect some
 * 10 % of the green light like the leaves of the trees (LEAF_REFLECTANCE in vegetation_common.glsl), straw about 30 %.
 */
vec3 grassReflectance(vec3 color) { return color * mix(0.65, 0.5, greenness(color)); }

/** Noise terms of biomeGround at one point: the same for every biome. */
struct GroundNoise {
    float clumps; // 4 m clumps
    float dry;    // 60 m dry patches
    float speck;  // fine speckle, near the camera only
};

GroundNoise groundNoise(vec3 p, float relDistance) {
    GroundNoise noise;

    // clumps of 4 m: their mean where they get as small as the pixels
    float seen = 1.0 - smoothstep(900.0, 2200.0, relDistance);
    noise.clumps = seen > 0.0 ? 0.5 * seen * gradientNoise(vec3(p.xz * 0.25, 1.7), 102u) + 0.5 : 0.5;
    noise.dry = smoothstep(0.05, 0.45, fbm(vec3(p.xz / 60.0, 3.1), 2, 101u));
    float near = 1.0 - smoothstep(20.0, 60.0, relDistance);
    noise.speck = near > 0.0 ? mix(1.0, 0.9 + 0.2 * (gradientNoise(p * 2.0, 103u) * 0.5 + 0.5), near) : 1.0;
    return noise;
}

/** Ground albedo of one biome at p (world), before slope rock / snow / underwater / strata. */
vec3 biomeGround(uint biome, GroundNoise noise, float relDistance) {
    float clumps = noise.clumps, dry = noise.dry, speck = noise.speck;
    vec3 a;
    switch (biome) {
        case BIOME_OCEAN:
        case BIOME_COAST: a = mix(vec3(0.60, 0.54, 0.40), vec3(0.52, 0.47, 0.34), clumps); break;
        case BIOME_RAINFOREST: a = mix(vec3(0.10, 0.15, 0.05), vec3(0.16, 0.12, 0.07), dry * 0.6); break;
        case BIOME_SAVANNA: a = mix(vec3(0.44, 0.37, 0.18), vec3(0.36, 0.33, 0.16), clumps) * mix(1.0, 0.8, dry); break;
        case BIOME_DESERT: a = mix(vec3(0.60, 0.43, 0.26), vec3(0.52, 0.36, 0.21), clumps * 0.7 + dry * 0.3); break;
        case BIOME_TEMPERATE: a = mix(vec3(0.17, 0.25, 0.08), vec3(0.24, 0.18, 0.10), dry * 0.55); break;
        case BIOME_GRASSLAND: a = mix(vec3(0.22, 0.34, 0.10), vec3(0.36, 0.33, 0.16), dry * 0.55); break;
        case BIOME_SWAMP: a = mix(vec3(0.12, 0.15, 0.07), vec3(0.08, 0.09, 0.06), clumps); break;
        case BIOME_CONIFEROUS: a = mix(vec3(0.13, 0.16, 0.08), vec3(0.20, 0.15, 0.10), dry * 0.6); break;
        case BIOME_TUNDRA: a = mix(vec3(0.20, 0.21, 0.12), vec3(0.30, 0.27, 0.17), clumps * 0.7 + dry * 0.3); break;
        case BIOME_ALPINE: a = mix(vec3(0.36, 0.34, 0.31), vec3(0.30, 0.30, 0.20), clumps * 0.5); break;
        case BIOME_AUTUMN: a = mix(vec3(0.33, 0.16, 0.06), vec3(0.24, 0.17, 0.07), clumps * 0.6 + dry * 0.4); break; // fallen leaves

        // petals
        case BIOME_CHERRY: a = mix(vec3(0.18, 0.28, 0.09), vec3(0.46, 0.29, 0.31), smoothstep(0.35, 0.75, clumps) * (1.0 - 0.6 * dry)); break;
        case BIOME_BADLANDS: a = mix(vec3(0.52, 0.24, 0.12), vec3(0.60, 0.34, 0.19), clumps * 0.5 + dry * 0.5); break;

        // dry leaves of the bamboo
        case BIOME_BAMBOO: a = mix(vec3(0.38, 0.32, 0.17), vec3(0.24, 0.21, 0.10), clumps * 0.6 + dry * 0.4); break;

        // from afar the flowers, near the camera the soil between the tufts
        case BIOME_LAVENDER:
            a = mix(mix(vec3(0.25, 0.22, 0.14), vec3(0.21, 0.24, 0.11), clumps),
                    mix(vec3(0.24, 0.17, 0.36), vec3(0.20, 0.21, 0.17), 0.35 * clumps + 0.4 * dry), smoothstep(60.0, 150.0, relDistance));
            break;
        case BIOME_SNOW: a = vec3(0.90, 0.92, 0.96); break;
        case BIOME_GLACIER:
        case BIOME_ICE_SHELF: a = mix(vec3(0.84, 0.89, 0.94), vec3(0.72, 0.83, 0.91), dry); break;
        case BIOME_POLAR_DESERT: a = mix(vec3(0.33, 0.31, 0.29), vec3(0.24, 0.23, 0.22), clumps); break;
        case BIOME_MOSS_TUNDRA: a = mix(vec3(0.20, 0.24, 0.07), vec3(0.32, 0.27, 0.11), dry * 0.7 + clumps * 0.3); break;
        case BIOME_SNOWY_TAIGA: a = mix(vec3(0.15, 0.13, 0.09), vec3(0.20, 0.17, 0.12), dry); break;
        case BIOME_BIRCH: a = mix(vec3(0.24, 0.25, 0.09), vec3(0.33, 0.26, 0.11), dry * 0.6 + clumps * 0.3); break;
        case BIOME_REDWOOD: a = mix(vec3(0.23, 0.13, 0.07), vec3(0.16, 0.12, 0.07), clumps); break;
        case BIOME_TEMPERATE_RAINFOREST: a = mix(vec3(0.10, 0.18, 0.05), vec3(0.16, 0.15, 0.07), dry * 0.5); break;
        case BIOME_MOSS_FOREST: a = mix(vec3(0.17, 0.26, 0.05), vec3(0.11, 0.18, 0.05), clumps); break;
        case BIOME_FLOWER_MEADOW: a = mix(vec3(0.21, 0.33, 0.10), vec3(0.33, 0.33, 0.14), dry * 0.5); break;

        // from afar the flowers of the heather
        case BIOME_HEATH:
            a = mix(mix(vec3(0.20, 0.17, 0.10), vec3(0.26, 0.24, 0.12), clumps),
                    mix(vec3(0.27, 0.13, 0.21), vec3(0.20, 0.19, 0.10), 0.3 * clumps + 0.5 * dry), smoothstep(60.0, 150.0, relDistance));
            break;
        case BIOME_GINKGO: a = mix(vec3(0.58, 0.46, 0.09), vec3(0.34, 0.29, 0.10), clumps * 0.5 + dry * 0.5); break;
        case BIOME_TERRACE_STEPPE: a = mix(vec3(0.34, 0.33, 0.15), vec3(0.44, 0.37, 0.20), dry * 0.6 + clumps * 0.3); break;
        case BIOME_DUNES: a = mix(vec3(0.68, 0.47, 0.25), vec3(0.62, 0.41, 0.21), dry * 0.6 + clumps * 0.2); break;
        case BIOME_GRAVEL_DESERT: a = mix(vec3(0.36, 0.30, 0.24), vec3(0.28, 0.23, 0.19), dry * 0.7 + clumps * 0.3); break;
        case BIOME_SALT_FLAT: a = mix(vec3(0.82, 0.81, 0.78), vec3(0.72, 0.69, 0.63), dry * 0.6); break;
        case BIOME_CACTUS_DESERT: a = mix(vec3(0.50, 0.36, 0.22), vec3(0.42, 0.32, 0.20), clumps * 0.5 + dry * 0.5); break;
        case BIOME_MEDITERRANEAN: a = mix(vec3(0.38, 0.33, 0.20), vec3(0.28, 0.28, 0.14), clumps * 0.6 + dry * 0.4); break;
        case BIOME_BAOBAB: a = mix(vec3(0.46, 0.33, 0.17), vec3(0.40, 0.33, 0.16), clumps); break;
        case BIOME_RED_SAVANNA: a = mix(vec3(0.44, 0.17, 0.08), vec3(0.38, 0.21, 0.10), clumps * 0.6 + dry * 0.4); break;
        case BIOME_DRY_FOREST: a = mix(vec3(0.32, 0.23, 0.12), vec3(0.26, 0.23, 0.10), dry); break;
        case BIOME_CLOUD_FOREST: a = mix(vec3(0.09, 0.15, 0.06), vec3(0.13, 0.12, 0.07), dry * 0.6); break;
        case BIOME_PEAT_BOG: a = mix(vec3(0.15, 0.11, 0.06), vec3(0.22, 0.20, 0.08), clumps * 0.6 + dry * 0.4); break;

        // rust and sulphur between the black rock
        case BIOME_VOLCANIC: a = mix(mix(vec3(0.095, 0.088, 0.088), vec3(0.17, 0.11, 0.085), dry), vec3(0.36, 0.31, 0.11), 0.4 * smoothstep(0.78, 0.92, clumps)); break;
        case BIOME_KARST: a = mix(vec3(0.17, 0.25, 0.08), vec3(0.26, 0.24, 0.13), dry * 0.6); break;
        case BIOME_CANYON: a = mix(vec3(0.54, 0.29, 0.16), vec3(0.60, 0.40, 0.25), clumps * 0.4 + dry * 0.6); break;
        case BIOME_MANGROVE: a = mix(vec3(0.17, 0.14, 0.10), vec3(0.11, 0.10, 0.08), clumps); break;
        case BIOME_CORAL_COAST: a = mix(vec3(0.80, 0.75, 0.66), vec3(0.74, 0.68, 0.57), clumps); break;
        case BIOME_BLACK_BEACH: a = mix(vec3(0.070, 0.068, 0.072), vec3(0.11, 0.105, 0.105), clumps); break;
        case BIOME_REEDS: a = mix(vec3(0.20, 0.20, 0.10), vec3(0.28, 0.25, 0.13), clumps); break;
        case BIOME_OASIS: a = mix(vec3(0.20, 0.27, 0.09), vec3(0.40, 0.33, 0.18), dry * 0.7); break;

        // pale sinter with rims of yellow and orange
        case BIOME_HOT_SPRINGS: a = mix(vec3(0.72, 0.68, 0.60), vec3(0.62, 0.36, 0.12), smoothstep(0.45, 0.8, clumps) * (1.0 - 0.6 * dry)); break;
        default: a = vec3(0.35, 0.33, 0.30); break;
    }
    a *= (0.86 + 0.28 * clumps) * speck;

    // the ground under grass and moss has the brightness of the blades: no ring where the tufts end
    float overgrown = clamp(GRASS_DENSITY[biome] / 20.0, 0.0, 1.0);
    a = mix(a, grassReflectance(a), max(overgrown, greenness(a)));

    // under a grass layer the ground shows through shaded gaps near the camera (blades exist there)
    float grass = overgrown * (1.0 - smoothstep(110.0, 150.0, relDistance));
    a = mix(a, a * vec3(0.45, 0.5, 0.4), 0.6 * grass);
    return a;
}

#endif
