//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-27.
//

#pragma once
#include <algorithm>
#include <array>
#include "Density.hpp"

namespace merutilm::biome {

    /** Surface biomes (design §3.3.1). Mirrored in shaders/include/climate.glsl: keep the order. */
    enum class Biome : uint32_t {
        OCEAN, COAST, RAINFOREST, SAVANNA, DESERT, TEMPERATE_FOREST, GRASSLAND, SWAMP, CONIFEROUS, TUNDRA, ALPINE, SNOW,
        EXTREME, AUTUMN, CHERRY, BADLANDS, BAMBOO, LAVENDER, COUNT
    };

    inline constexpr std::array<const char *, static_cast<size_t>(Biome::COUNT)> BIOME_NAMES = {
            "ocean", "coast", "rainforest", "savanna", "desert", "temperate", "grassland", "swamp", "coniferous",
            "tundra", "alpine", "snow", "extreme", "autumn", "cherry", "badlands", "bamboo", "lavender"};
    inline constexpr std::array<const char *, static_cast<size_t>(Biome::COUNT)> BIOME_NAMES_KO = {
            "바다", "해안", "열대우림", "사바나", "사막", "온대 활엽수림", "초원", "습지", "침엽수림",
            "툰드라", "고산 암석", "설원", "극한 고도", "단풍숲", "벚꽃숲", "황무지", "대나무숲", "라벤더 들판"};

    /** How a biome looks on the map, as a colour of the screen (0 .. 1); the ground itself varies, see climate.glsl. */
    inline constexpr std::array<glm::vec3, static_cast<size_t>(Biome::COUNT)> BIOME_COLORS = {{
            // ocean, coast, rainforest, savanna
            {0.22f, 0.45f, 0.62f}, {0.86f, 0.80f, 0.62f}, {0.24f, 0.50f, 0.24f}, {0.80f, 0.68f, 0.36f},

            // desert, temperate forest, grassland, swamp
            {0.90f, 0.68f, 0.44f}, {0.38f, 0.62f, 0.30f}, {0.58f, 0.74f, 0.36f}, {0.42f, 0.48f, 0.30f},

            // coniferous, tundra, alpine, snow
            {0.26f, 0.44f, 0.36f}, {0.60f, 0.58f, 0.42f}, {0.62f, 0.60f, 0.57f}, {0.94f, 0.96f, 0.99f},

            // extreme, autumn forest, cherry grove, badlands
            {0.76f, 0.82f, 0.92f}, {0.86f, 0.44f, 0.20f}, {0.94f, 0.70f, 0.76f}, {0.80f, 0.42f, 0.26f},

            // bamboo grove, lavender field
            {0.56f, 0.70f, 0.34f}, {0.64f, 0.54f, 0.84f},
    }};

    /** Per biome: trees and understory shrubs per m^2 (CPU placement; grass densities live in climate.glsl). */
    struct BiomeVegetation {
        float trees;
        float understory;
    };
    inline constexpr std::array<BiomeVegetation, static_cast<size_t>(Biome::COUNT)> BIOME_VEGETATION = {{
            {0, 0},                     // ocean
            {1 / 700.0f, 1 / 140.0f},   // coast
            {1 / 55.0f, 1 / 12.0f},     // rainforest
            {1 / 650.0f, 1 / 90.0f},    // savanna
            {1 / 1400.0f, 1 / 180.0f},  // desert
            {1 / 85.0f, 1 / 38.0f},     // temperate forest
            {1 / 2200.0f, 1 / 160.0f},  // grassland
            {1 / 150.0f, 1 / 28.0f},    // swamp
            {1 / 70.0f, 1 / 60.0f},     // coniferous
            {1 / 900.0f, 1 / 22.0f},    // tundra (mostly dwarf shrubs)
            {1 / 1600.0f, 1 / 70.0f},   // alpine
            {0, 0},                     // snow
            {0, 0},                     // extreme
            {1 / 80.0f, 1 / 45.0f},     // autumn forest
            {1 / 140.0f, 1 / 60.0f},    // cherry grove
            {1 / 1500.0f, 1 / 170.0f},  // badlands
            {1 / 26.0f, 1 / 90.0f},     // bamboo grove (clumps of culms)
            {1 / 2000.0f, 1 / 400.0f},  // lavender field
    }};

    struct BiomeSample {
        Biome primary;
        Biome secondary;
        float blend;        // weight of the secondary biome (0 .. 0.5)
        float temperature;  // effective (lapse rate applied), deg C
        float humidity;     // 0 .. 1
    };

    namespace climate {
        inline float temperature_sea(const glm::vec2 xz, const uint32_t seed) { return calc::climate_temperature_sea(xz, seed); }

        inline float humidity(const glm::vec2 xz, const uint32_t seed) { return calc::climate_humidity(xz, seed); }

        /** Representative climate of a biome: temperature (deg C), humidity and geology (calc::climate_geology). */
        struct ClimatePoint {
            Biome biome;
            float t;
            float h;
            float g;
        };
        inline constexpr std::array<ClimatePoint, 13> CLIMATE_POINTS = {{
                {Biome::RAINFOREST, 27, 0.85f, 0.0f},
                {Biome::SAVANNA, 26, 0.42f, 0.0f},
                {Biome::DESERT, 28, 0.10f, -0.2f},
                {Biome::TEMPERATE_FOREST, 13, 0.70f, 0.0f},
                {Biome::GRASSLAND, 14, 0.32f, 0.0f},
                {Biome::CONIFEROUS, 2, 0.62f, 0.0f},
                {Biome::TUNDRA, -6, 0.35f, 0.0f},
                {Biome::SNOW, -15, 0.5f, 0.0f},
                {Biome::AUTUMN, 7, 0.48f, 0.3f},
                {Biome::CHERRY, 17, 0.53f, 0.2f},
                {Biome::BADLANDS, 20, 0.12f, 0.5f},
                {Biome::BAMBOO, 21, 0.70f, 0.2f},
                {Biome::LAVENDER, 20, 0.32f, -0.4f},
        }};

        /** The two biomes nearest to a climate. blend: weight of the second (0 .. 0.5). */
        struct BiomePair {
            Biome first;
            Biome second;
            float blend;
        };

        inline BiomePair biome_of(const float temperature, const float humidity, const float geology) {
            float d0 = 1e9f, d1 = 1e9f;
            BiomePair pair = {Biome::GRASSLAND, Biome::GRASSLAND, 0.0f};
            for (const ClimatePoint &c: CLIMATE_POINTS) {
                const float d = glm::length(glm::vec3((temperature - c.t) / 20.0f, (humidity - c.h) / 0.35f, (geology - c.g) * 0.4f));
                if (d < d0) {
                    d1 = d0;
                    pair.second = pair.first;
                    d0 = d;
                    pair.first = c.biome;
                } else if (d < d1) {
                    d1 = d;
                    pair.second = c.biome;
                }
            }
            pair.blend = 0.5f * (1.0f - glm::smoothstep(0.0f, 0.22f, d1 - d0));
            return pair;
        }

        /** The biome of a whole zone, from the climate at its centre on the ground without mountains. */
        struct ZoneBiome {
            Biome biome;
            bool swampy; // its low ground is a swamp
        };

        inline ZoneBiome zone_biome(const glm::vec2 centre, const uint32_t seed) {
            float level;
            const float t = calc::climate_temperature_sea(centre, seed, &level);
            const float h = humidity(centre, seed);
            return {biome_of(t - 0.0065f * level, h, calc::climate_geology(centre, seed)).first, calc::swamp_zone(t, h)};
        }

        /** The biomes of the zones at one point: at least 15 km wide, blended over calc::ZONE_BORDER. */
        struct Zone {
            ZoneBiome first;
            ZoneBiome second;
            float blend;  // weight of the second (0 .. 0.5)
            float swamp;  // share of swampy zones (0 .. 1)
        };

        inline Zone zone_at(const glm::vec2 xz, const uint32_t seed) {
            const calc::ZoneWeights zones = calc::zone_weights(xz, seed);
            std::array<ZoneBiome, 3> biomes = {};
            std::array<float, 3> weights = {zones.weights[0], zones.weights[1], zones.weights[2]};
            for (size_t i = 0; i < 3; ++i) {
                if (weights[i] > 0.0f) biomes[i] = zone_biome(zones.centres[i], seed);
                for (size_t k = 0; k < i; ++k) { // neighbours of one kind are one zone
                    if (weights[i] > 0.0f && weights[k] > 0.0f && biomes[i].biome == biomes[k].biome && biomes[i].swampy == biomes[k].swampy) {
                        weights[k] += weights[i];
                        weights[i] = 0.0f;
                    }
                }
            }
            size_t a = 0;
            for (size_t i = 1; i < 3; ++i) if (weights[i] > weights[a]) a = i;
            size_t b = a == 0 ? 1 : 0;
            for (size_t i = 0; i < 3; ++i) if (i != a && weights[i] > weights[b]) b = i;
            if (weights[b] <= 0.0f) return {biomes[a], biomes[a], 0.0f, biomes[a].swampy ? 1.0f : 0.0f};
            const float blend = weights[b] / (weights[a] + weights[b]);
            return {biomes[a], biomes[b], blend, (biomes[a].swampy ? 1.0f - blend : 0.0f) + (biomes[b].swampy ? blend : 0.0f)};
        }

        /** What the biome of a place depends on besides its ground; hardly changes within 100 m. */
        struct ClimateColumn {
            float temperatureSea;
            float humidity;
            float level;  // height of the land without mountains and hills (m)
            Zone zone;
        };

        inline ClimateColumn climate_column(const glm::vec2 xz, const uint32_t seed) {
            ClimateColumn column;
            column.temperatureSea = calc::climate_temperature_sea(xz, seed, &column.level);
            column.humidity = humidity(xz, seed);
            column.zone = zone_at(xz, seed);
            return column;
        }

        /** Lays another biome with a weight (0 .. 1) over a sample; the stronger of the two shares stays visible. */
        inline void overlay(BiomeSample &s, const Biome biome, const float weight) {
            if (weight >= 0.5f) {
                s.secondary = s.primary;
                s.primary = biome;
                s.blend = 1.0f - weight;
            } else if (weight > s.blend) {
                s.secondary = biome;
                s.blend = weight;
            }
        }

        /**
         * height: ground height (m, sea level 0); upY: ground normal y (1 = flat).
         * The biome of the zone; in the mountains, 400 - 900 m above the land around them, the biome of the climate at that
         * height. The rules (ocean, coast, alpine, swamp, extreme) follow the ground: the strongest is laid over it.
         */
        inline BiomeSample sample(const ClimateColumn &column, const float height, const float upY) {
            const float tEff = column.temperatureSea - 0.0065f * std::max(height, 0.0f);
            const float hum = column.humidity;
            const Zone &zone = column.zone;
            BiomeSample s = {zone.first.biome, zone.second.biome, zone.blend, tEff, hum};

            const float mountain = glm::smoothstep(400.0f, 900.0f, height - column.level);
            if (mountain > 0.0f) {
                const BiomePair belt = biome_of(tEff, hum, 0.0f);
                overlay(s, belt.first, mountain);
                if (mountain >= 0.5f && belt.blend > s.blend) {
                    s.secondary = belt.second;
                    s.blend = belt.blend;
                }
            }

            Biome rule = Biome::OCEAN;
            float w = 0;
            const auto consider = [&](const Biome b, const float weight) {
                if (weight > w) {
                    w = weight;
                    rule = b;
                }
            };
            consider(Biome::COAST, 1.0f - glm::smoothstep(1.5f, 3.5f, height));
            consider(Biome::OCEAN, 1.0f - glm::smoothstep(-3.0f, -1.0f, height));
            consider(Biome::ALPINE, glm::smoothstep(0.62f, 0.5f, upY) * glm::smoothstep(15.0f, 30.0f, height));
            consider(Biome::SWAMP, calc::swamp_weight(height, zone.swamp));
            consider(Biome::EXTREME, glm::smoothstep(7800.0f, 8200.0f, height));
            overlay(s, rule, w);
            return s;
        }

        inline BiomeSample sample(const glm::vec2 xz, const float height, const float upY, const uint32_t seed) {
            return sample(climate_column(xz, seed), height, upY);
        }

        /**
         * Temperature and humidity that decide which species grow at a place: mostly those typical of its biome, so that a
         * whole zone has its trees. random: 0 .. 1, draws one of the two biomes at a border. Coasts, cliffs: the real climate.
         */
        inline glm::vec2 species_climate(const BiomeSample &s, const float random) {
            constexpr float LOCAL_SHARE = 0.3f;
            constexpr glm::vec2 SWAMP_CLIMATE = {20.0f, 0.95f};
            const glm::vec2 local = {s.temperature, s.humidity};
            const Biome biome = random < s.blend ? s.secondary : s.primary;
            if (biome == Biome::SWAMP) return glm::mix(SWAMP_CLIMATE, local, LOCAL_SHARE);
            const auto point = std::ranges::find(CLIMATE_POINTS, biome, &ClimatePoint::biome);
            return point == CLIMATE_POINTS.end() ? local : glm::mix(glm::vec2(point->t, point->h), local, LOCAL_SHARE);
        }
    } // namespace climate
} // namespace merutilm::biome
