//
// Created by Claude Opus 5.6 on 2026-12-26.
//

#include "PlantPlacement.hpp"
#include "GroundPlacement.hpp"
#include "MeshBuilder.hpp"
#include "RuinPlacement.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include "../terrain/Climate.hpp"
#include "../terrain/Density.hpp"
#include "TreeGenerator.hpp"

namespace merutilm::biome {

    namespace {
        uint32_t hash32(uint32_t x) {
            x ^= x >> 16;
            x *= 0x7feb352du;
            x ^= x >> 15;
            x *= 0x846ca68bu;
            x ^= x >> 16;
            return x;
        }

        float unit(const uint32_t h) { return static_cast<float>(h >> 8) * (1.0f / 16777216.0f); }

        /** m, ground height: corals and icebergs below it, plants of the land above it. */
        constexpr float SEA_PLANTS_TOP = -1.8f;

        /** Plants of the sea at a depth, per m^2: corals on sunlit bottoms, icebergs over deep ones. */
        float marineDensity(const Biome coast, const float depth, const bool understory) {
            if (coast == Biome::CORAL_COAST && understory) return glm::smoothstep(1.8f, 3.0f, depth) * glm::smoothstep(16.0f, 9.0f, depth) / 14.0f;
            if (coast == Biome::ICE_SHELF && !understory) return glm::smoothstep(5.0f, 25.0f, depth) / 16000.0f;
            return 0.0f;
        }

        /**
         * Species drawn by lot (random: 0 .. 1): from the flora of the biome, or without one with the fitness for climate
         * (temperature, humidity) as weight; empty when nothing grows here. base: ground height, below 0 only what lives in the sea.
         */
        std::optional<size_t> chooseSpecies(const Biome biome, const glm::vec2 climate, const float base, const float mountain,
                                            const bool understory, const float random) {
            const auto &species = defaultSpecies();
            const std::vector<FloraEntry> &flora = floraOf(biome);
            std::vector<float> weights(species.size());
            for (const FloraEntry &entry: flora) weights[entry.species] = entry.weight;
            float total = 0;
            for (size_t s = 0; s < species.size(); ++s) {
                if (flora.empty()) weights[s] = speciesFitness(species[s], climate.x, climate.y);
                const bool marine = species[s].seaFloor || species[s].afloat;
                if (species[s].understory != understory || marine != (base < SEA_PLANTS_TOP)) weights[s] = 0.0f;
                if (species[s].beachOnly && (base < 0.5f || base > 3.5f)) weights[s] = 0.0f;
                if (species[s].mountainOnly && mountain < 0.3f) weights[s] = 0.0f;
                total += weights[s];
            }
            if (total <= 0) return std::nullopt;
            float pick = random * total;
            size_t chosen = 0;
            for (; chosen + 1 < species.size(); ++chosen) {
                pick -= weights[chosen];
                if (pick < 0) break;
            }
            return weights[chosen] > 0 ? std::optional(chosen) : std::nullopt;
        }

        /** A fallen trunk comes to rest across the slope on the highest ground beneath it. False: its ends would hang in the air. */
        bool liesDown(Plant &log, const uint32_t seed) {
            constexpr float SCATTER = 0.52f, STEEP = 0.08f, HANGS = 0.2f;

            // of its radius at the foot: how deep it has sunk in, how high the ground reaches up its side at most
            constexpr float SINKS = 0.3f, BURIED = 1.1f;
            if (glm::length(log.slope) > STEEP) {
                // the trunk lies along (cos yaw, -sin yaw); its own yaw says how far it is off and where its foot is
                const float turn = log.yaw / 6.2831853f, across = std::atan2(log.slope.x, log.slope.y);
                log.yaw = across + SCATTER * (glm::fract(16.0f * turn) - 0.5f) + (turn < 0.5f ? 0.0f : 3.1415927f);
            }
            const TreeSpecies &species = defaultSpecies()[log.species];
            mesh::Rng rng(mesh::seedOf(seed, log.species, log.variant));
            const float length = rng.uniform(species.height.x, species.height.y) * log.scale, radius = length * rng.uniform(0.035f, 0.05f);
            const glm::vec2 way = {std::cos(log.yaw), -std::sin(log.yaw)}, at = {static_cast<float>(log.position.x), static_cast<float>(log.position.z)};
            std::array<float, 5> ground = {};
            for (size_t k = 0; k < ground.size(); ++k) {
                const glm::vec2 there = at + 0.225f * length * (static_cast<float>(k) - 2.0f) * way;
                ground[k] = calc::surface_height(there.x, there.y, seed);
            }
            const float lies = std::max(ground[2] - SINKS * radius, *std::ranges::max_element(ground) - BURIED * radius);
            log.position.y = lies;
            log.ground = ground[2] - lies;
            return std::min(ground.front(), ground.back()) > lies - HANGS;
        }

        /** The plant at (x, z), if one grows there. h: random bits of the spot, maxDensity: of all biomes (1 / m^2), local: climate of the cell. */
        std::optional<Plant> plantAt(const uint32_t seed, const double x, const double z, const uint32_t h,
                                     const float maxDensity, const bool understory, const climate::ClimateColumn &local) {
            const glm::vec2 xz = {static_cast<float>(x), static_cast<float>(z)};
            const calc::TerrainColumn column = calc::terrain_column(xz, seed);
            const float base = column.height;
            const bool marine = base < SEA_PLANTS_TOP;

            // the bottom of most seas is bare
            if (marine) {
                const Biome coast = climate::coast_sample(local).primary;
                if (marineDensity(coast, -base, understory) <= 0.0f) return std::nullopt;
            }
            // cave entrances stay in sight
            const calc::CaveMouth &mouth = column.mouth;
            if (mouth.open > 0.0f && mouth.along > -40.0f && mouth.along < 20.0f && std::abs(mouth.across) < 13.0f) return std::nullopt;
            float mountain; // of the last neighbour, 2 m away: close enough for mountainOnly
            const float bx = calc::base_height(xz + glm::vec2(2, 0), seed, &mountain) - base;
            const float bz = calc::base_height(xz + glm::vec2(0, 2), seed, &mountain) - base;
            const float upY = 2.0f / std::sqrt(4.0f + bx * bx + bz * bz);
            const BiomeSample climate = marine ? climate::coast_sample(local) : climate::sample(local, base, upY, column.water);

            // only mangroves stand in the sea
            const Biome biome = climate::drawn_biome(climate, unit(hash32(h ^ 0x3C3C3Cu)));
            const float lowest = biome == Biome::MANGROVE ? -0.9f : 0.8f;
            if (!marine && base < lowest - 0.3f) return std::nullopt;
            const BiomeVegetation v0 = BIOME_VEGETATION[static_cast<size_t>(climate.primary)];
            const BiomeVegetation v1 = BIOME_VEGETATION[static_cast<size_t>(climate.secondary)];
            const float density = marine ? marineDensity(biome, -base, understory)
                                         : glm::mix(understory ? v0.understory : v0.trees, understory ? v1.understory : v1.trees, climate.blend);
            if (unit(hash32(h ^ 0x1234567u)) * maxDensity >= density) return std::nullopt;
            const std::optional<size_t> chosen =
                    chooseSpecies(biome, climate::species_climate(climate, biome), base, mountain, understory, unit(hash32(h ^ 0x77777u)));
            if (!chosen) return std::nullopt;
            const TreeSpecies &species = defaultSpecies()[*chosen];

            // icebergs lie two metres deep in the water
            const float y = species.afloat ? -2.0f : calc::surface_height(column, seed);

            // too little light at the bottom of a pit
            constexpr float PIT = 40.0f;
            if (!species.afloat && y < base - PIT && column.cliff.rise <= 0.0f) return std::nullopt;

            // water / wet beach
            if (!marine && y < lowest) return std::nullopt;

            // nor on lava, molten or cooled
            if (column.water.kind == calc::InlandWater::LAVA) return std::nullopt;

            // rivers and lakes: nothing in the water or on the wet margin
            if (column.water.kind != calc::InlandWater::NONE && y < column.water.level + 0.6f) return std::nullopt;
            // standing swamp water: only bald cypress grows in it
            const float wet = column.swamp >= 0.5f && y < base + calc::SWAMP_WATER_OFFSET ? calc::swamp_standing_at(xz, base, seed) : 0.0f;
            if (wet > 0.0f && y < calc::swamp_level(base, wet) && species.name != "낙우송") return std::nullopt;
            // steep ground (true surface): sample two neighbours
            const float sx = calc::surface_height(xz.x + 1.5f, xz.y, seed) - y;
            const float sz = calc::surface_height(xz.x, xz.y + 1.5f, seed) - y;
            const float maxSlope = species.mountainOnly ? 1.5f : understory ? 1.0f : 0.75f;
            if (!species.afloat && std::sqrt(sx * sx + sz * sz) / 1.5f > maxSlope) return std::nullopt;

            const uint32_t h2 = hash32(h ^ 0xABCDEFu);
            Plant plant = {.position = {x, y - 0.25, z},
                         .yaw = unit(h2) * 6.2831853f,
                         .scale = 0.82f + 0.36f * unit(hash32(h2)),
                         .tint = 0.86f + 0.28f * unit(hash32(h2 ^ 0x55u)),
                         .species = static_cast<uint16_t>(*chosen),
                         .variant = static_cast<uint8_t>(hash32(h2 ^ 0x99u) & 3u)};

            // moss wants moist air and hardly any frost
            const glm::vec2 air = climate::species_climate(climate, biome);
            plant.damp = glm::smoothstep(0.42f, 0.80f, air.y) * glm::smoothstep(-6.0f, 3.0f, air.x);
            plant.temperature = air.x;

            plant.slope = glm::vec2(sx, sz) / 1.5f;
            plant.ground = 0.25f;
            if (species.archetype == TreeArchetype::LOG && !liesDown(plant, seed)) return std::nullopt;

            // the ground around it has the soil of its drawn height (biomeSample in the shader of the terrain)
            // and the snow of that; what stands in the sea or floats there stays wet
            if (!marine && !species.afloat) {
                const float up = 1.0f / std::sqrt(1.0f + glm::dot(plant.slope, plant.slope));
                const BiomeSample ground = climate::sample(local, y, up, column.water);
                plant.soil = groundSoil(ground);
                plant.snow = static_cast<uint8_t>(127.0f * climate::snow_load(ground, {xz.x, y, xz.y}, up, column.water.heat) + 0.5f);
                plant.frozen = climate.temperature < climate::SNOWFALL;
            }

            return plant;
        }
    } // namespace

    std::optional<size_t> treeSpeciesAt(const Biome biome, const glm::vec2 climate, const float random) {
        constexpr float INLAND = 50.0f;
        return chooseSpecies(biome, climate, INLAND, 0.0f, false, random);
    }

    std::vector<Plant> placePlants(const uint32_t seed, const glm::ivec2 cell, const bool understory) {
        float maxDensity = 0;
        for (const BiomeVegetation &v: BIOME_VEGETATION) maxDensity = std::max(maxDensity, understory ? v.understory : v.trees);
        const double spacing = 1.0 / std::sqrt(static_cast<double>(maxDensity));
        const int32_t perAxis = static_cast<int32_t>(std::ceil(PLANT_CELL / spacing));
        const double step = PLANT_CELL / perAxis;
        const climate::ClimateColumn local = climate::climate_column((glm::vec2(cell) + 0.5f) * static_cast<float>(PLANT_CELL), seed);
        std::vector<Plant> out;
        for (int32_t j = 0; j < perAxis; ++j) {
            for (int32_t i = 0; i < perAxis; ++i) {
                const uint32_t h = hash32(static_cast<uint32_t>(cell.x * perAxis + i) * 0x9E3779B1u ^
                                          hash32(static_cast<uint32_t>(cell.y * perAxis + j) ^ seed ^ (understory ? 0x5A5A5A5Au : 0u)));
                const double x = (cell.x * perAxis + i + unit(h)) * step;
                const double z = (cell.y * perAxis + j + unit(hash32(h))) * step;
                if (const auto plant = plantAt(seed, x, z, h, maxDensity, understory, local)) out.push_back(*plant);
            }
        }
        if (!understory && !out.empty()) { // no trees in the ruins
            for (const RuinSite &site: ruinsNear(seed, (glm::dvec2(cell) + 0.5) * PLANT_CELL, PLANT_CELL * 0.7072)) {
                std::erase_if(out, [&site](const Plant &p) {
                    return glm::distance(glm::dvec2(p.position.x, p.position.z), site.centre) < site.radius + 2.0;
                });
            }
        }
        return out;
    }
} // namespace merutilm::biome
