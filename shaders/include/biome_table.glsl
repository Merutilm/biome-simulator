//
// Created by Claude Opus 5.6 on 2026-12-27.
//
// The surface biomes and the climates they stand for: GPU mirror of src/terrain/BiomeTable.hpp (keep in sync).

#ifndef BIOME_TABLE_GLSL
#define BIOME_TABLE_GLSL

const uint BIOME_OCEAN = 0u;
const uint BIOME_COAST = 1u;
const uint BIOME_RAINFOREST = 2u;
const uint BIOME_SAVANNA = 3u;
const uint BIOME_DESERT = 4u;
const uint BIOME_TEMPERATE = 5u;
const uint BIOME_GRASSLAND = 6u;
const uint BIOME_SWAMP = 7u;
const uint BIOME_CONIFEROUS = 8u;
const uint BIOME_TUNDRA = 9u;
const uint BIOME_ALPINE = 10u;
const uint BIOME_SNOW = 11u;
const uint BIOME_EXTREME = 12u;
const uint BIOME_AUTUMN = 13u;
const uint BIOME_CHERRY = 14u;
const uint BIOME_BADLANDS = 15u;
const uint BIOME_BAMBOO = 16u;
const uint BIOME_LAVENDER = 17u;
const uint BIOME_GLACIER = 18u;
const uint BIOME_POLAR_DESERT = 19u;
const uint BIOME_MOSS_TUNDRA = 20u;
const uint BIOME_SNOWY_TAIGA = 21u;
const uint BIOME_BIRCH = 22u;
const uint BIOME_REDWOOD = 23u;
const uint BIOME_TEMPERATE_RAINFOREST = 24u;
const uint BIOME_MOSS_FOREST = 25u;
const uint BIOME_FLOWER_MEADOW = 26u;
const uint BIOME_HEATH = 27u;
const uint BIOME_GINKGO = 28u;
const uint BIOME_TERRACE_STEPPE = 29u;
const uint BIOME_DUNES = 30u;
const uint BIOME_GRAVEL_DESERT = 31u;
const uint BIOME_SALT_FLAT = 32u;
const uint BIOME_CACTUS_DESERT = 33u;
const uint BIOME_MEDITERRANEAN = 34u;
const uint BIOME_BAOBAB = 35u;
const uint BIOME_RED_SAVANNA = 36u;
const uint BIOME_DRY_FOREST = 37u;
const uint BIOME_CLOUD_FOREST = 38u;
const uint BIOME_PEAT_BOG = 39u;
const uint BIOME_VOLCANIC = 40u;
const uint BIOME_KARST = 41u;
const uint BIOME_CANYON = 42u;
const uint BIOME_ICE_SHELF = 43u;
const uint BIOME_MANGROVE = 44u;
const uint BIOME_CORAL_COAST = 45u;
const uint BIOME_BLACK_BEACH = 46u;
const uint BIOME_REEDS = 47u;
const uint BIOME_OASIS = 48u;
const uint BIOME_HOT_SPRINGS = 49u;

// added to the biome of a zone: volcanic ground (black beaches, hot springs) / its low ground is a swamp
const uint ZONE_YOUNG = 64u;
const uint ZONE_SWAMPY = 128u;

// temperature (deg C), humidity, geology and biome (climate::CLIMATE_POINTS)
const vec4 CLIMATE_POINTS[35] = vec4[35](
    vec4(27.0, 0.85, 0.0, float(BIOME_RAINFOREST)),
    vec4(26.0, 0.42, 0.0, float(BIOME_SAVANNA)),
    vec4(28.0, 0.13, 0.1, float(BIOME_DESERT)),
    vec4(13.0, 0.7, 0.0, float(BIOME_TEMPERATE)),
    vec4(14.0, 0.32, 0.0, float(BIOME_GRASSLAND)),
    vec4(2.0, 0.62, 0.0, float(BIOME_CONIFEROUS)),
    vec4(-6.0, 0.35, 0.0, float(BIOME_TUNDRA)),
    vec4(-15.0, 0.5, 0.0, float(BIOME_SNOW)),
    vec4(7.0, 0.48, 0.3, float(BIOME_AUTUMN)),
    vec4(17.0, 0.53, 0.2, float(BIOME_CHERRY)),
    vec4(20.0, 0.12, 0.5, float(BIOME_BADLANDS)),
    vec4(21.0, 0.7, 0.2, float(BIOME_BAMBOO)),
    vec4(20.0, 0.32, -0.4, float(BIOME_LAVENDER)),
    vec4(-20.0, 0.7, 0.0, float(BIOME_GLACIER)),
    vec4(-18.0, 0.1, 0.0, float(BIOME_POLAR_DESERT)),
    vec4(-4.0, 0.6, 0.0, float(BIOME_MOSS_TUNDRA)),
    vec4(-9.0, 0.7, 0.0, float(BIOME_SNOWY_TAIGA)),
    vec4(4.0, 0.55, 0.3, float(BIOME_BIRCH)),
    vec4(11.0, 0.8, -0.5, float(BIOME_REDWOOD)),
    vec4(10.0, 0.92, 0.0, float(BIOME_TEMPERATE_RAINFOREST)),
    vec4(6.0, 0.85, -0.5, float(BIOME_MOSS_FOREST)),
    vec4(15.0, 0.45, 0.0, float(BIOME_FLOWER_MEADOW)),
    vec4(7.0, 0.35, -0.4, float(BIOME_HEATH)),
    vec4(11.0, 0.55, 0.4, float(BIOME_GINKGO)),
    vec4(16.0, 0.28, 0.4, float(BIOME_TERRACE_STEPPE)),
    vec4(27.0, 0.08, -0.3, float(BIOME_DUNES)),
    vec4(23.0, 0.05, 0.1, float(BIOME_GRAVEL_DESERT)),
    vec4(23.0, 0.1, -0.9, float(BIOME_SALT_FLAT)),
    vec4(25.0, 0.2, 0.2, float(BIOME_CACTUS_DESERT)),
    vec4(18.0, 0.38, 0.3, float(BIOME_MEDITERRANEAN)),
    vec4(29.0, 0.32, -0.4, float(BIOME_BAOBAB)),
    vec4(27.0, 0.3, 0.4, float(BIOME_RED_SAVANNA)),
    vec4(27.0, 0.58, 0.0, float(BIOME_DRY_FOREST)),
    vec4(19.0, 0.9, 0.3, float(BIOME_CLOUD_FOREST)),
    vec4(5.0, 0.95, -0.5, float(BIOME_PEAT_BOG))
);

// the two biomes nearest to a climate. blend: weight of the second (0 .. 0.5)
struct BiomePair {
    uint first;
    uint second;
    float blend;
};

BiomePair biomeOf(float temperature, float humidity, float geology) {
    float d0 = 1e9, d1 = 1e9;
    BiomePair pair = BiomePair(BIOME_GRASSLAND, BIOME_GRASSLAND, 0.0);
    [[dont_unroll]] for (int i = 0; i < CLIMATE_POINTS.length(); ++i) {
        vec4 c = CLIMATE_POINTS[i];
        float d = length((vec3(temperature, humidity, geology) - c.xyz) * vec3(1.0 / 20.0, 1.0 / 0.35, 0.4));
        if (d < d0) {
            d1 = d0; pair.second = pair.first; d0 = d; pair.first = uint(c.w);
        } else if (d < d1) {
            d1 = d; pair.second = uint(c.w);
        }
    }
    pair.blend = 0.5 * (1.0 - smoothstep(0.0, 0.22, d1 - d0));
    return pair;
}

// The biome of a whole zone (climate::zone_biome_of), + ZONE_YOUNG, + ZONE_SWAMPY.
uint zoneBiomeOf(float temperatureSea, float level, float humidity, float geology) {
    float t = temperatureSea - 0.0065 * level;
    uint biome = biomeOf(t, humidity, geology).first;

    // zones of the ground: the kind of the rock decides
    if (geology >= 0.8) biome = BIOME_VOLCANIC;
    else if (geology >= 0.5 && t >= 15.0 && t <= 30.0 && humidity <= 0.35) biome = BIOME_CANYON;
    else if (geology <= -0.6 && t >= 16.0 && t <= 29.0 && humidity >= 0.55) biome = BIOME_KARST;
    bool swampy = biome == BIOME_PEAT_BOG || (humidity > 0.76 && temperatureSea > 9.0);
    return biome + (geology >= 0.6 ? ZONE_YOUNG : 0u) + (swampy ? ZONE_SWAMPY : 0u);
}

// biomes whose ground has a shape of its own: zoneRelief
bool shapedBiome(uint biome) {
    return biome == BIOME_DUNES || biome == BIOME_TERRACE_STEPPE || biome == BIOME_SALT_FLAT || biome == BIOME_VOLCANIC ||
           biome == BIOME_KARST || biome == BIOME_CANYON;
}

// biomes without the lumps of the 3D noise: wind and water have levelled the ground
bool calmBiome(uint biome) { return biome == BIOME_DUNES || biome == BIOME_SALT_FLAT; }

bool coastBiome(uint biome) { return biome == BIOME_COAST || (biome >= BIOME_ICE_SHELF && biome <= BIOME_BLACK_BEACH); }

// biomes around rivers and lakes
bool shoreBiome(uint biome) { return biome >= BIOME_REEDS && biome <= BIOME_HOT_SPRINGS; }

#endif
