//
// Created by Claude Opus 5.6 on 2026-12-26.
//

#include "PlantPlacement.hpp"
#include "GroundPlacement.hpp"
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

        // places along a fallen trunk at which the ground beneath it is known
        constexpr uint32_t TRUNK_SPOTS = 9;
        using TrunkSpots = std::array<float, TRUNK_SPOTS>;

        /** A line above heights (m) at places along a trunk, as close to them as it gets. */
        struct RestLine {
            // at along = 0, and how far the lowest height lies below the line
            float level = 0;
            float slope = 0;
            float spread = 1e9f;
        };

        RestLine restLine(const TrunkSpots &along, const TrunkSpots &heights, const float steepest) {
            RestLine best;
            for (uint32_t pair = 0; pair < TRUNK_SPOTS * TRUNK_SPOTS; ++pair) {
                const uint32_t i = pair / TRUNK_SPOTS, j = pair % TRUNK_SPOTS;
                const float slope = i < j ? (heights[j] - heights[i]) / (along[j] - along[i]) : 1e9f;
                if (!(std::abs(slope) <= steepest)) continue;
                float low = 1e9f, high = -1e9f;
                for (uint32_t k = 0; k < TRUNK_SPOTS; ++k) {
                    const float over = heights[k] - slope * along[k];
                    low = std::min(low, over);
                    high = std::max(high, over);
                }
                if (high - low < best.spread) best = {high, slope, high - low};
            }
            return best;
        }

        /**
         * A fallen trunk comes to rest on the ground that is drawn: turned across steep slopes, tilted as the ground beneath it, and sunk
         * in until no part hangs in the air. False: the ground is too uneven for it.
         */
        bool liesDown(Plant &log, const uint32_t seed) {
            constexpr uint32_t TURNS = 6;

            // up to the first slope a trunk stays however it has fallen, from the second one on only across; rad off that at most
            constexpr float GENTLE = 0.12f, STEEP = 0.55f, ANY = 1.5707963f, ACROSS = 0.22f;

            // of its radius: how deep it has sunk in where it rests, how deep it may lie where the ground rises
            constexpr float SINKS = 0.3f, DEEPEST = 1.2f;

            // m, how high a part may hang over the ground, and its slope at most
            constexpr float HANGS = 0.05f, STEEPEST = 0.55f;
            const FallenTrunk trunk = fallenTrunk(defaultSpecies()[log.species], seed, log.species, log.variant);

            // its own yaw says where it begins to look for a place, and where its foot is
            const float turn = log.yaw / 6.2831853f, across = std::atan2(log.slope.x, log.slope.y), thin = trunk.radiusAt(1.0f) * log.scale;
            const float reach = glm::mix(ANY, ACROSS, glm::smoothstep(GENTLE, STEEP, glm::length(log.slope))), end = turn < 0.5f ? 0.0f : 3.1415927f;
            const glm::dvec2 at = {log.position.x, log.position.z};
            DrawnGround drawn(seed);
            const float middle = drawn.height(at);
            for (uint32_t k = 0; k < TURNS; ++k) {
                const float yaw = across + reach * (2.0f * glm::fract(16.0f * turn + 0.381966f * static_cast<float>(k)) - 1.0f) + end;
                const float c = std::cos(yaw), s = std::sin(yaw), climbs = c * log.slope.x - s * log.slope.y;

                // where its foot would be if this part lay on the ground. A tilted trunk reaches less far
                TrunkSpots along = {}, heights = {};
                for (uint32_t i = 0; i < TRUNK_SPOTS; ++i) {
                    const float u = static_cast<float>(i) / (TRUNK_SPOTS - 1);
                    const glm::vec2 o = trunk.axis(u) * glm::vec2(log.scale / std::sqrt(1.0f + climbs * climbs), log.scale);
                    along[i] = o.x;
                    heights[i] = drawn.height(at + glm::dvec2(c * o.x + s * o.y, -s * o.x + c * o.y)) + (1.0f - SINKS - FallenTrunk::RISE) * trunk.radiusAt(u) * log.scale;
                }
                const bool closed = std::ranges::all_of(heights, [](const float y) { return std::isfinite(y); });
                const RestLine line = restLine(along, heights, STEEPEST);

                // deeper where a part would hang: the soil has given way
                const float deeper = std::max(line.spread - SINKS * thin - HANGS, 0.0f);
                if (!closed || !std::isfinite(middle) || deeper > (DEEPEST - SINKS) * thin) continue;
                log.yaw = yaw;
                log.tilt = std::atan(line.slope);
                log.position.y = line.level - deeper;
                log.ground = middle - (line.level - deeper);
                return true;
            }
            return false;
        }

        /**
         * Does a plant find a footing on the ground that is drawn? At the rim of a cliff the mesh cuts the corner away, or hangs over its
         * foot. y: height of the exact surface
         */
        bool standsFast(const glm::dvec2 xz, const float y, const float steepest, const uint32_t seed) {
            // m, and how deep the drawn ground may lie below the exact one
            constexpr double AROUND = 1.0;
            constexpr float GAP = 0.2f;
            DrawnGround drawn(seed);

            // NaN is no footing
            const float foot = drawn.height(xz);
            if (!(std::abs(foot - y) < GAP)) return false;
            constexpr glm::dvec2 SIDES[] = {{-AROUND, 0}, {AROUND, 0}, {0, -AROUND}, {0, AROUND}};
            return std::ranges::all_of(SIDES, [&](const glm::dvec2 side) {
                return std::abs(drawn.height(xz + side) - foot) < static_cast<float>(AROUND) * steepest;
            });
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
            if (!species.afloat && column.cliff.rise > 0.0f && !standsFast({x, z}, y, maxSlope, seed)) return std::nullopt;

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
