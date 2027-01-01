//
// Created by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <glm/glm.hpp>
#include "CaveBiome.hpp"
#include "Climate.hpp"
#include "Density.hpp"
#include "Flood.hpp"

/** Shallow water that is no surface of its own but a look of the ground: the same patches as the shaders draw. */
namespace merutilm::biome::calc {

    // m, where nothing but dry ground is
    inline constexpr float NO_WATER = -1e9f;

    /**
     * m, the open water over the ground of a column: the sea, rivers, lakes and swamps, else NO_WATER. Not lava.
     * ground: surface_height of the column
     */
    inline float water_level(const TerrainColumn &column, const float ground, const uint32_t seed) {
        const InlandWater &water = column.water;
        float level = Constants::SEA_LEVEL;
        if (water.kind != InlandWater::NONE && water.weight > 0.5f) {
            if (water.kind == InlandWater::LAVA) return NO_WATER;
            level = water.level;
        } else if (column.swamp >= 0.5f) {
            level = std::max(level, swamp_level(column.height, swamp_standing_at(column.xz, column.height, seed)));
        }
        return ground < level ? level : NO_WATER;
    }

    /** Whether water of this level is ice (water.frag). */
    inline bool freezes(const float level, const float temperature) {
        constexpr float SEA_FREEZES = -7.0f, LAKE_FREEZES = -5.0f;
        return temperature < (level > Constants::SEA_LEVEL ? LAKE_FREEZES : SEA_FREEZES);
    }

    /** Height of the normal of the ground at p, as the mesh has it. */
    inline float ground_up(const glm::vec3 p, const uint32_t seed) {
        constexpr float STEP = 1.0f;
        const auto slope = [&](const glm::vec3 way) { return terrain_density(p - way, seed) - terrain_density(p + way, seed); };
        const glm::vec3 n = {slope({STEP, 0, 0}), slope({0, STEP, 0}), slope({0, 0, STEP})};
        return n.y / std::max(glm::length(n), 1e-6f);
    }

    /** puddle in rain.glsl. wetness: WeatherCycle::groundWetnessAt */
    inline float rain_puddle(const glm::vec3 p, const float up, const float wetness) {
        const float level = glm::smoothstep(0.955f, 0.992f, up) * wetness;
        if (level <= 0.0f) return 0.0f;
        const float hollow = gradient_noise({p.x / 5.5f, p.z / 5.5f, 2.7f}, 170u) + 0.6f * gradient_noise({p.x / 1.7f, p.z / 1.7f, 5.2f}, 171u) +
                             0.12f * gradient_noise({p.x / 0.5f, p.z / 0.5f, 8.4f}, 172u);

        // the last of the water stands only in the deepest places, otherwise it would end in a line where the level is 0
        return glm::smoothstep(0.0f, 0.10f, hollow + 0.42f * level - 0.58f - 0.8f * std::max(1.0f - 5.0f * level, 0.0f));
    }

    /** swampFilm in surface_colors.glsl. */
    inline float swamp_film(const glm::vec3 p, const float up) {
        return glm::smoothstep(0.95f, 0.99f, up) * glm::smoothstep(0.0f, 0.3f, gradient_noise(p / 6.0f, 188u));
    }

    /** caveSurface in cave.glsl. wetness: cave_wetness, less in dry rock */
    inline float cave_puddle(const glm::vec3 p, const float up, const float wetness) {
        const float level = glm::smoothstep(0.90f, 0.97f, up) * glm::smoothstep(0.45f, 0.8f, wetness);
        if (level <= 0.0f) return 0.0f;
        return level * glm::smoothstep(0.02f, 0.10f, gradient_noise(p / 3.5f, 144u) + 0.15f * gradient_noise(p / 0.9f, 145u));
    }

    /**
     * 0 .. 1, water on the ground at p that a foot steps into: the sea, rivers and lakes, swamps, puddles of the rain and of the caves.
     * depth: m of rock above p, wetness: of open ground after rain, WeatherCycle::groundWetnessAt,
     * flood: FloodHistory::getField
     */
    inline float water_underfoot(const glm::vec3 p, const float depth, const float wetness, const uint32_t seed, const FloodField &flood = {}) {
        const TerrainColumn column = terrain_column({p.x, p.z}, seed);
        if (depth > 3.0f) {
            const float damp = cave_wetness(p, seed) * (1.0f - glm::smoothstep(6000.0f, 14700.0f, -p.y));
            if (damp < 0.45f) return 0.0f;
            const float ground = surface_height(column, seed);
            const CaveShares caves = climate::cave_shares(p, depth, climate::cave_surroundings(climate::climate_column({p.x, p.z}, seed), ground), seed);
            const float broken = caves[CaveBiome::GRANITE] + caves[CaveBiome::BASALT];
            return cave_puddle(p, ground_up(p, seed), damp * (1.0f - 0.6f * broken) * (1.0f - caves[CaveBiome::LAVA]) * (1.0f - caves[CaveBiome::ICE]));
        }

        const BiomeSample sample = climate::sample({p.x, p.z}, p.y, 1.0f, seed);
        if (p.y < Constants::SEA_LEVEL + 0.1f) return freezes(Constants::SEA_LEVEL, sample.temperature) ? 0.0f : 1.0f;
        const InlandWater water = flooded_water(column, flood, seed);

        // the slope below a waterfall lies far under the level of the river above it, but is dry
        const float above = p.y - water.level;
        const bool wet = water.kind != InlandWater::NONE && water.kind != InlandWater::LAVA && (water.weight > 0.5f || above > -2.5f);
        if (wet && water.weight > 0.0f && above < 0.03f) return freezes(water.level, sample.temperature) ? 0.0f : 1.0f;
        if (sample.temperature <= 0.0f) return 0.0f;

        const auto swampy = [](const Biome biome) { return biome == Biome::SWAMP || biome == Biome::PEAT_BOG || biome == Biome::MANGROVE; };
        const auto sandy = [](const Biome biome) {
            return biome == Biome::OCEAN || biome == Biome::COAST || biome == Biome::CORAL_COAST || biome == Biome::BLACK_BEACH || biome == Biome::DUNES ||
                   biome == Biome::DESERT || biome == Biome::CANYON;
        };
        const float bog = swampy(sample.primary) ? (1.0f - sample.blend) * swamp_standing_at({p.x, p.z}, column.height, seed) : 0.0f;
        const float seepage = (sandy(sample.primary) ? 1.0f - sample.blend : 0.0f) + (sandy(sample.secondary) ? sample.blend : 0.0f);
        const float rained = wetness * glm::smoothstep(0.0f, 1.0f, sample.temperature) * (1.0f - seepage);
        if (bog <= 0.0f && rained <= 0.0f) return 0.0f;
        const float up = ground_up(p, seed);
        return std::max(bog * swamp_film(p, up), rain_puddle(p, up, rained));
    }
} // namespace merutilm::biome::calc
