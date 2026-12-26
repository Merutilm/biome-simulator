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

        /** Representative (T, H) of the climate biomes; distance in (T / 20, H / 0.35). */
        struct ClimatePoint {
            Biome biome;
            float t;
            float h;
        };
        inline constexpr std::array<ClimatePoint, 13> CLIMATE_POINTS = {{
                {Biome::RAINFOREST, 27, 0.85f},
                {Biome::SAVANNA, 26, 0.42f},
                {Biome::DESERT, 28, 0.10f},
                {Biome::TEMPERATE_FOREST, 13, 0.70f},
                {Biome::GRASSLAND, 14, 0.32f},
                {Biome::CONIFEROUS, 2, 0.62f},
                {Biome::TUNDRA, -6, 0.35f},
                {Biome::SNOW, -15, 0.5f},
                {Biome::AUTUMN, 7, 0.48f},
                {Biome::CHERRY, 17, 0.53f},
                {Biome::BADLANDS, 20, 0.12f},
                {Biome::BAMBOO, 21, 0.70f},
                {Biome::LAVENDER, 20, 0.32f},
        }};

        /**
         * height: ground height (m, sea level 0); upY: ground normal y (1 = flat).
         * Rule biomes (ocean, coast, alpine, snow, extreme) override the climate biomes with a weight; the strongest
         * rule weight >= 0.5 becomes primary, otherwise it is the secondary.
         */
        inline BiomeSample sample(const glm::vec2 xz, const float height, const float upY, const uint32_t seed) {
            const float tEff = temperature_sea(xz, seed) - 0.0065f * std::max(height, 0.0f);
            const float hum = humidity(xz, seed);
            float d0 = 1e9f, d1 = 1e9f;
            Biome b0 = Biome::GRASSLAND, b1 = Biome::GRASSLAND;
            for (const ClimatePoint &c: CLIMATE_POINTS) {
                const float dt = (tEff - c.t) / 20.0f, dh = (hum - c.h) / 0.35f;
                const float d = std::sqrt(dt * dt + dh * dh);
                if (d < d0) {
                    d1 = d0;
                    b1 = b0;
                    d0 = d;
                    b0 = c.biome;
                } else if (d < d1) {
                    d1 = d;
                    b1 = c.biome;
                }
            }
            BiomeSample s = {b0, b1, 0.5f * (1.0f - glm::smoothstep(0.0f, 0.22f, d1 - d0)), tEff, hum};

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
            consider(Biome::SWAMP, calc::swamp_weight(xz, height, seed));
            consider(Biome::EXTREME, glm::smoothstep(7800.0f, 8200.0f, height));
            if (w >= 0.5f) {
                s.secondary = s.primary;
                s.primary = rule;
                s.blend = 1.0f - w;
            } else if (w > 0.0f) {
                s.secondary = rule;
                s.blend = w;
            }
            return s;
        }
    } // namespace climate
} // namespace merutilm::biome
