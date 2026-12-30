//
// Created by Claude Opus 5.6 on 2026-12-27.
// Modified by Claude Opus 5.6 on 2026-12-30.
//
// The surface biomes and the climates they stand for: no terrain in here, so that the terrain can ask for the biome of a zone.

#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include "../localization/TextKey.hpp"

namespace merutilm::biome {

    /** Surface biomes (design §3.3.1). Mirrored in shaders/include/biome_table.glsl: keep the order. */
    enum class Biome : uint32_t {
        OCEAN, COAST, RAINFOREST, SAVANNA, DESERT, TEMPERATE_FOREST, GRASSLAND, SWAMP, CONIFEROUS, TUNDRA, ALPINE, SNOW,
        EXTREME, AUTUMN, CHERRY, BADLANDS, BAMBOO, LAVENDER,
        GLACIER, POLAR_DESERT, MOSS_TUNDRA, SNOWY_TAIGA, BIRCH, REDWOOD, TEMPERATE_RAINFOREST, MOSS_FOREST, FLOWER_MEADOW,
        HEATH, GINKGO, TERRACE_STEPPE, DUNES, GRAVEL_DESERT, SALT_FLAT, CACTUS_DESERT, MEDITERRANEAN, BAOBAB, RED_SAVANNA,
        DRY_FOREST, CLOUD_FOREST, PEAT_BOG, VOLCANIC, KARST, CANYON, ICE_SHELF, MANGROVE, CORAL_COAST, BLACK_BEACH, REEDS,
        OASIS, HOT_SPRINGS, COUNT
    };

    inline constexpr std::array<const char *, static_cast<size_t>(Biome::COUNT)> BIOME_NAMES = {
            "ocean", "coast", "rainforest", "savanna", "desert", "temperate", "grassland", "swamp", "coniferous",
            "tundra", "alpine", "snow", "extreme", "autumn", "cherry", "badlands", "bamboo", "lavender",
            "glacier", "polar-desert", "moss-tundra", "snowy-taiga", "birch", "redwood", "temperate-rainforest",
            "moss-forest", "flower-meadow", "heath", "ginkgo", "terrace-steppe", "dunes", "gravel-desert", "salt-flat",
            "cactus-desert", "mediterranean", "baobab", "red-savanna", "dry-forest", "cloud-forest", "peat-bog", "volcanic",
            "karst", "canyon", "ice-shelf", "mangrove", "coral-coast", "black-beach", "reeds", "oasis", "hot-springs"};
    /** What the player reads: Localization::get. */
    inline constexpr std::array<TextKey, static_cast<size_t>(Biome::COUNT)> BIOME_TEXTS = [] {
        using enum TextKey;
        return std::array<TextKey, static_cast<size_t>(Biome::COUNT)>{
            BIOME_OCEAN, BIOME_COAST, BIOME_RAINFOREST, BIOME_SAVANNA, BIOME_DESERT, BIOME_TEMPERATE_FOREST, BIOME_GRASSLAND,
            BIOME_SWAMP, BIOME_CONIFEROUS, BIOME_TUNDRA, BIOME_ALPINE, BIOME_SNOW, BIOME_EXTREME, BIOME_AUTUMN, BIOME_CHERRY,
            BIOME_BADLANDS, BIOME_BAMBOO, BIOME_LAVENDER, BIOME_GLACIER, BIOME_POLAR_DESERT, BIOME_MOSS_TUNDRA,
            BIOME_SNOWY_TAIGA, BIOME_BIRCH, BIOME_REDWOOD, BIOME_TEMPERATE_RAINFOREST, BIOME_MOSS_FOREST,
            BIOME_FLOWER_MEADOW, BIOME_HEATH, BIOME_GINKGO, BIOME_TERRACE_STEPPE, BIOME_DUNES, BIOME_GRAVEL_DESERT,
            BIOME_SALT_FLAT, BIOME_CACTUS_DESERT, BIOME_MEDITERRANEAN, BIOME_BAOBAB, BIOME_RED_SAVANNA, BIOME_DRY_FOREST,
            BIOME_CLOUD_FOREST, BIOME_PEAT_BOG, BIOME_VOLCANIC, BIOME_KARST, BIOME_CANYON, BIOME_ICE_SHELF, BIOME_MANGROVE,
            BIOME_CORAL_COAST, BIOME_BLACK_BEACH, BIOME_REEDS, BIOME_OASIS, BIOME_HOT_SPRINGS};
    }();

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

            // glacier, polar desert, moss tundra, snowy taiga
            {0.78f, 0.89f, 0.97f}, {0.72f, 0.70f, 0.66f}, {0.52f, 0.62f, 0.32f}, {0.62f, 0.72f, 0.74f},

            // birch, redwood, temperate rainforest, moss forest
            {0.62f, 0.74f, 0.40f}, {0.30f, 0.40f, 0.26f}, {0.20f, 0.46f, 0.34f}, {0.36f, 0.54f, 0.20f},

            // flower meadow, heath, ginkgo, terrace steppe
            {0.86f, 0.76f, 0.44f}, {0.60f, 0.44f, 0.56f}, {0.93f, 0.80f, 0.28f}, {0.72f, 0.72f, 0.42f},

            // dunes, gravel desert, salt flat, cactus desert
            {0.95f, 0.78f, 0.52f}, {0.62f, 0.55f, 0.47f}, {0.95f, 0.94f, 0.90f}, {0.80f, 0.62f, 0.36f},

            // mediterranean, baobab, red savanna, dry forest
            {0.60f, 0.64f, 0.40f}, {0.80f, 0.60f, 0.38f}, {0.78f, 0.42f, 0.24f}, {0.56f, 0.56f, 0.26f},

            // cloud forest, peat bog, volcanic, karst
            {0.32f, 0.56f, 0.44f}, {0.42f, 0.36f, 0.28f}, {0.30f, 0.26f, 0.27f}, {0.46f, 0.60f, 0.44f},

            // canyon, ice shelf, mangrove, coral coast
            {0.76f, 0.46f, 0.32f}, {0.86f, 0.95f, 1.00f}, {0.36f, 0.54f, 0.42f}, {0.62f, 0.88f, 0.84f},

            // black beach, reeds, oasis, hot springs
            {0.26f, 0.27f, 0.30f}, {0.68f, 0.66f, 0.36f}, {0.34f, 0.68f, 0.38f}, {0.90f, 0.80f, 0.60f},
    }};

    /** Per biome: trees and understory shrubs per m^2 (CPU placement; grass densities live in climate.glsl). */
    struct BiomeVegetation {
        float trees;
        float understory;
    };
    inline constexpr std::array<BiomeVegetation, static_cast<size_t>(Biome::COUNT)> BIOME_VEGETATION = {{
            {0, 0},
            {1 / 700.0f, 1 / 140.0f},
            {1 / 55.0f, 1 / 12.0f},
            {1 / 650.0f, 1 / 90.0f},
            {1 / 1400.0f, 1 / 180.0f},
            {1 / 85.0f, 1 / 38.0f},
            {1 / 2200.0f, 1 / 160.0f},
            {1 / 150.0f, 1 / 28.0f},
            {1 / 70.0f, 1 / 60.0f},
            {1 / 900.0f, 1 / 22.0f},
            {1 / 1600.0f, 1 / 70.0f},
            {0, 0},
            {0, 0},
            {1 / 80.0f, 1 / 45.0f},
            {1 / 140.0f, 1 / 60.0f},
            {1 / 1500.0f, 1 / 170.0f},
            {1 / 26.0f, 1 / 90.0f},
            {1 / 2000.0f, 1 / 400.0f},

            // glacier, polar desert, moss tundra, snowy taiga
            {0, 0}, {0, 1 / 260.0f}, {1 / 2500.0f, 1 / 60.0f}, {1 / 75.0f, 1 / 90.0f},

            // birch, redwood, temperate rainforest, moss forest
            {1 / 70.0f, 1 / 60.0f}, {1 / 190.0f, 1 / 30.0f}, {1 / 75.0f, 1 / 16.0f}, {1 / 95.0f, 1 / 34.0f},

            // flower meadow, heath, ginkgo, terrace steppe
            {1 / 2600.0f, 1 / 320.0f}, {1 / 2600.0f, 1 / 90.0f}, {1 / 95.0f, 1 / 110.0f}, {1 / 2800.0f, 1 / 130.0f},

            // dunes, gravel desert, salt flat, cactus desert
            {0, 1 / 9000.0f}, {0, 1 / 60.0f}, {0, 0}, {1 / 190.0f, 1 / 50.0f},

            // mediterranean, baobab, red savanna, dry forest
            {1 / 260.0f, 1 / 24.0f}, {1 / 520.0f, 1 / 130.0f}, {1 / 520.0f, 1 / 80.0f}, {1 / 80.0f, 1 / 32.0f},

            // cloud forest, peat bog, volcanic, karst
            {1 / 55.0f, 1 / 14.0f}, {1 / 1500.0f, 1 / 60.0f}, {0, 1 / 45.0f}, {1 / 130.0f, 1 / 20.0f},

            // canyon, ice shelf, mangrove, coral coast
            {1 / 1800.0f, 1 / 150.0f}, {0, 0}, {1 / 38.0f, 1 / 60.0f}, {1 / 420.0f, 1 / 150.0f},

            // black beach, reeds, oasis, hot springs
            {0, 1 / 120.0f}, {1 / 1500.0f, 1 / 300.0f}, {1 / 95.0f, 1 / 30.0f}, {0, 1 / 220.0f},
    }};

    namespace climate {
        /** Representative climate of a biome: temperature (deg C), humidity and geology (calc::climate_geology). */
        struct ClimatePoint {
            Biome biome;
            float t;
            float h;
            float g;
        };
        inline constexpr std::array<ClimatePoint, 35> CLIMATE_POINTS = {{
                {Biome::RAINFOREST, 27, 0.85f, 0.0f},
                {Biome::SAVANNA, 26, 0.42f, 0.0f},
                {Biome::DESERT, 28, 0.13f, 0.1f},
                {Biome::TEMPERATE_FOREST, 13, 0.7f, 0.0f},
                {Biome::GRASSLAND, 14, 0.32f, 0.0f},
                {Biome::CONIFEROUS, 2, 0.62f, 0.0f},
                {Biome::TUNDRA, -6, 0.35f, 0.0f},
                {Biome::SNOW, -15, 0.5f, 0.0f},
                {Biome::AUTUMN, 7, 0.48f, 0.3f},
                {Biome::CHERRY, 17, 0.53f, 0.2f},
                {Biome::BADLANDS, 20, 0.12f, 0.5f},
                {Biome::BAMBOO, 21, 0.7f, 0.2f},
                {Biome::LAVENDER, 20, 0.32f, -0.4f},
                {Biome::GLACIER, -20, 0.7f, 0.0f},
                {Biome::POLAR_DESERT, -18, 0.1f, 0.0f},
                {Biome::MOSS_TUNDRA, -4, 0.6f, 0.0f},
                {Biome::SNOWY_TAIGA, -9, 0.7f, 0.0f},
                {Biome::BIRCH, 4, 0.55f, 0.3f},
                {Biome::REDWOOD, 11, 0.8f, -0.5f},
                {Biome::TEMPERATE_RAINFOREST, 10, 0.92f, 0.0f},
                {Biome::MOSS_FOREST, 6, 0.85f, -0.5f},
                {Biome::FLOWER_MEADOW, 15, 0.45f, 0.0f},
                {Biome::HEATH, 7, 0.35f, -0.4f},
                {Biome::GINKGO, 11, 0.55f, 0.4f},
                {Biome::TERRACE_STEPPE, 16, 0.28f, 0.4f},
                {Biome::DUNES, 27, 0.08f, -0.3f},
                {Biome::GRAVEL_DESERT, 23, 0.05f, 0.1f},
                {Biome::SALT_FLAT, 23, 0.1f, -0.9f},
                {Biome::CACTUS_DESERT, 25, 0.2f, 0.2f},
                {Biome::MEDITERRANEAN, 18, 0.38f, 0.3f},
                {Biome::BAOBAB, 29, 0.32f, -0.4f},
                {Biome::RED_SAVANNA, 27, 0.3f, 0.4f},
                {Biome::DRY_FOREST, 27, 0.58f, 0.0f},
                {Biome::CLOUD_FOREST, 19, 0.9f, 0.3f},
                {Biome::PEAT_BOG, 5, 0.95f, -0.5f},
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

            // its low ground is a swamp
            bool swampy;

            // volcanic ground: black beaches, hot springs
            bool young;

            bool operator==(const ZoneBiome &) const = default;
        };

        /** temperatureSea: at sea level, level: height of the land there (m) */
        inline ZoneBiome zone_biome_of(const float temperatureSea, const float level, const float humidity, const float geology) {
            const float t = temperatureSea - 0.0065f * level;
            Biome biome = biome_of(t, humidity, geology).first;

            // zones of the ground: the kind of the rock decides
            if (geology >= 0.8f) biome = Biome::VOLCANIC;
            else if (geology >= 0.5f && t >= 15.0f && t <= 30.0f && humidity <= 0.35f) biome = Biome::CANYON;
            else if (geology <= -0.6f && t >= 16.0f && t <= 29.0f && humidity >= 0.55f) biome = Biome::KARST;
            const bool swampy = biome == Biome::PEAT_BOG || (humidity > 0.76f && temperatureSea > 9.0f);
            return {biome, swampy, geology >= 0.6f};
        }

        /** Biomes whose ground has a shape of its own: calc::zone_relief. */
        inline bool shaped(const Biome biome) {
            return biome == Biome::DUNES || biome == Biome::TERRACE_STEPPE || biome == Biome::SALT_FLAT || biome == Biome::VOLCANIC ||
                   biome == Biome::KARST || biome == Biome::CANYON;
        }

        /** Biomes without the lumps of the 3D noise: wind and water have levelled the ground. */
        inline bool calm(const Biome biome) { return biome == Biome::DUNES || biome == Biome::SALT_FLAT; }

        inline bool is_coast(const Biome biome) {
            return biome == Biome::COAST || (biome >= Biome::ICE_SHELF && biome <= Biome::BLACK_BEACH);
        }

        /** Biomes around rivers and lakes. */
        inline bool is_shore(const Biome biome) { return biome >= Biome::REEDS && biome <= Biome::HOT_SPRINGS; }
    } // namespace climate
} // namespace merutilm::biome
