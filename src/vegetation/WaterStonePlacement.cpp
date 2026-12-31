//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "WaterStonePlacement.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <optional>
#include "RuinPlacement.hpp"
#include "TreeGenerator.hpp"
#include "terrain/Climate.hpp"
#include "terrain/Puddles.hpp"

namespace merutilm::biome {

    namespace {
        // m, the ground may lie so deep; deeper water hides the stones anyway
        constexpr float SHALLOWEST = 0.10f, DEEPEST = 1.1f;

        // share of its height that a stone sits in the ground
        constexpr float SUNK = 0.18f;

        uint32_t hash32(uint32_t x) {
            x ^= x >> 16;
            x *= 0x7feb352du;
            x ^= x >> 15;
            x *= 0x846ca68bu;
            x ^= x >> 16;
            return x;
        }

        /** Random numbers of one stone, 0 .. 1. */
        class Dice {
            uint32_t state;

        public:
            explicit Dice(const uint32_t state) : state(state) {}

            float next() {
                state = hash32(state + 0x9E3779B9u);
                return static_cast<float>(state >> 8) * (1.0f / 16777216.0f);
            }

            float between(const float low, const float high) { return low + (high - low) * next(); }
        };

        /** Outline of a stone at scale 1 (m, foot at 0). */
        struct StoneShape {
            float top = 0;
            std::vector<glm::vec3> points = {};

            /** Half the width at a height. */
            [[nodiscard]] float radiusAt(const float y) const {
                float widest = 0;
                for (const glm::vec3 &p: points) {
                    if (std::abs(p.y - y) < 0.22f * top) widest = std::max(widest, 0.5f * (std::abs(p.x) + std::abs(p.z) + std::hypot(p.x, p.z)) * 0.72f);
                }
                return widest;
            }
        };

        const StoneShape &shapeOf(const uint32_t seed, const uint32_t species, const uint32_t variant) {
            static std::mutex mutex;
            static std::map<std::array<uint32_t, 3>, StoneShape> known;
            std::lock_guard lock(mutex);
            const auto [place, fresh] = known.try_emplace({seed, species, variant});
            StoneShape &shape = place->second;
            if (fresh) {
                for (const VegetationVertex &v: generateTree(defaultSpecies()[species], seed, species, variant, 2).vertices) shape.points.push_back(v.position);
                for (const glm::vec3 &p: shape.points) shape.top = std::max(shape.top, p.y);
            }
            return shape;
        }

        uint32_t speciesNamed(const char *name) {
            const auto &species = defaultSpecies();
            return static_cast<uint32_t>(std::ranges::find_if(species, [name](const TreeSpecies &s) { return s.name == name; }) - species.begin());
        }

        /** The rock that the land is made of. */
        uint32_t rockOf(const Biome biome, const bool large) {
            static const uint32_t LAVA = speciesNamed("화산암"), LIME = speciesNamed("석회암"), STONE = speciesNamed("바위"), BOULDER = speciesNamed("큰 바위");
            switch (biome) {
                case Biome::VOLCANIC:
                case Biome::BLACK_BEACH: return LAVA;
                case Biome::KARST:
                case Biome::MEDITERRANEAN: return LIME;
                default: return large ? BOULDER : STONE;
            }
        }

        /** 0 .. 1, how stony the water is, by its kind and the land around it. */
        float stoniness(const calc::TerrainColumn &column, const Biome biome, const glm::vec2 xz) {
            switch (biome) {
                case Biome::SWAMP:
                case Biome::PEAT_BOG:
                case Biome::MANGROVE:
                case Biome::DUNES:
                case Biome::SALT_FLAT:
                case Biome::OASIS:
                case Biome::ICE_SHELF: return 0.0f;
                default: break;
            }
            switch (column.water.kind) {
                case calc::InlandWater::LAVA:
                case calc::InlandWater::CRATER: return 0.0f;

                // the current washes the mud away and leaves the stones
                case calc::InlandWater::RIVER: return glm::mix(0.25f, 1.0f, glm::smoothstep(0.2f, 0.9f, glm::length(column.water.flow)));
                case calc::InlandWater::LAKE: return 0.35f;
                default: break;
            }

            // stretches of the coast that are rocky, between beaches without a stone
            const float rocky = calc::gradient_noise({xz.x / 170.0f, 4.3f, xz.y / 170.0f}, 224u);
            return (biome == Biome::BLACK_BEACH ? 0.8f : 0.6f) * glm::smoothstep(biome == Biome::BLACK_BEACH ? -0.1f : 0.08f, 0.25f, rocky);
        }

        /** The stone at a point, if it fits into the water there. size: 0 .. 1 */
        std::optional<WaterStone> stoneAt(const uint32_t seed, const glm::dvec2 at, const float size, const float chance, Dice &dice) {
            const auto xz = glm::vec2(at);
            const calc::TerrainColumn column = calc::terrain_column(xz, seed);
            const float ground = calc::surface_height(column, seed), level = calc::water_level(column, ground, seed), depth = level - ground;
            if (level == calc::NO_WATER || depth < SHALLOWEST || depth > DEEPEST || column.swamp >= 0.5f) return std::nullopt;

            // not where water falls, nor in the mouths of caves
            if (column.cliff.rise > 0.0f && std::abs(column.cliff.line.distance) < (column.cliff.fall ? 25.0f : 6.0f)) return std::nullopt;
            const calc::CaveMouth &mouth = column.mouth;
            if (mouth.open > 0.0f && mouth.along > -40.0f && mouth.along < 20.0f && std::abs(mouth.across) < 13.0f) return std::nullopt;
            const BiomeSample land = climate::sample(xz, level, 1.0f, seed);
            const Biome biome = climate::drawn_biome(land, dice.next());
            if (dice.next() >= chance * stoniness(column, biome, xz) || calc::freezes(level, land.temperature)) return std::nullopt;
            const float sx = calc::surface_height(xz.x + 1.5f, xz.y, seed) - ground, sz = calc::surface_height(xz.x, xz.y + 1.5f, seed) - ground;
            if (std::hypot(sx, sz) / 1.5f > 0.75f) return std::nullopt;

            const bool covered = dice.next() > 0.65f;
            const float above = covered ? -dice.between(0.05f, 0.3f) : glm::mix(0.05f, 0.5f, size * dice.between(0.6f, 1.0f));
            const uint32_t species = rockOf(biome, depth > 0.7f), variant = static_cast<uint32_t>(dice.next() * 4.0f) & 3u;
            const StoneShape &shape = shapeOf(seed, species, variant);
            const float height = (depth + above) / (1.0f - SUNK), scale = height / shape.top;
            if (height < 0.12f || scale < 0.3f || scale > 1.9f) return std::nullopt;
            return WaterStone{.at = at,
                              .radius = scale * shape.radiusAt(shape.top - std::max(above, 0.0f) / scale),
                              .above = above,
                              .level = level,
                              .flow = column.water.kind == calc::InlandWater::RIVER ? column.water.flow : glm::vec2(0.0f),
                              .sea = level <= Constants::SEA_LEVEL,
                              .plant = {.position = {at.x, static_cast<double>(ground - SUNK * height), at.y},
                                        .yaw = dice.next() * 6.2831853f,
                                        .scale = scale,
                                        .tint = dice.between(0.85f, 1.1f),
                                        .species = static_cast<uint16_t>(species),
                                        .variant = static_cast<uint8_t>(variant)}};
        }

        /** Whether water that is shallow somewhere may lie in a cell. */
        bool waterIn(const uint32_t seed, const glm::dvec2 corner) {
            // the noise of the ground moves the shore away from the line of the base height
            constexpr float LOWEST = -10.0f, HIGHEST = 9.0f;
            bool found = false;
            for (int32_t i = 0; i < 9 && !found; ++i) {
                const auto xz = glm::vec2(corner + glm::dvec2(i % 3, i / 3) * (0.5 * PLANT_CELL));
                float mountain;
                calc::InlandWater water;
                calc::Cliff cliff;
                calc::ZoneGround zone;
                const float base = calc::base_height_water(xz, seed, &mountain, water, cliff, zone);
                found = (base > LOWEST && base < HIGHEST) || water.weight > 0.0f || water.reach > 0.0f;
            }
            return found;
        }
    } // namespace

    std::vector<WaterStone> placeWaterStones(const uint32_t seed, const glm::ivec2 cell) {
        constexpr int32_t SPOTS = 16;
        constexpr double STEP = PLANT_CELL / SPOTS;
        std::vector<WaterStone> out;
        const glm::dvec2 corner = glm::dvec2(cell) * PLANT_CELL;
        if (!waterIn(seed, corner)) return out;
        for (int32_t i = 0; i < SPOTS * SPOTS; ++i) {
            const glm::ivec2 spot = cell * SPOTS + glm::ivec2(i % SPOTS, i / SPOTS);
            Dice dice(hash32(static_cast<uint32_t>(spot.x) * 0x9E3779B1u ^ hash32(static_cast<uint32_t>(spot.y) ^ seed ^ 0x57A7E5u)));
            const glm::dvec2 at = (glm::dvec2(spot) + glm::dvec2(dice.next(), dice.next())) * STEP;

            // groups with empty water between them
            const float crowd = glm::smoothstep(0.04f, 0.32f, calc::gradient_noise({static_cast<float>(at.x) / 13.0f, 7.1f, static_cast<float>(at.y) / 13.0f}, seed + 223u));
            if (crowd <= 0.0f) continue;
            const float size = std::pow(dice.next(), 1.6f);
            const std::optional<WaterStone> stone = stoneAt(seed, at, size, 0.75f * crowd, dice);
            if (stone) out.push_back(*stone);

            // what has broken off a large one
            const uint32_t pieces = stone && stone->radius > 0.3f ? static_cast<uint32_t>(dice.next() * 3.6f) : 0u;
            for (uint32_t k = 0; k < pieces; ++k) {
                const float angle = dice.next() * 6.2831853f, away = stone->radius * dice.between(1.3f, 2.8f);
                const auto piece = stoneAt(seed, at + glm::dvec2(std::cos(angle), std::sin(angle)) * static_cast<double>(away), 0.35f * dice.next(), 1.5f, dice);
                if (piece && piece->radius < 0.8f * stone->radius) out.push_back(*piece);
            }
        }
        if (!out.empty()) {
            for (const RuinSite &site: ruinsNear(seed, (glm::dvec2(cell) + 0.5) * PLANT_CELL, PLANT_CELL * 0.7072)) {
                std::erase_if(out, [&site](const WaterStone &s) { return glm::distance(s.at, site.centre) < site.radius + 2.0; });
            }
        }
        return out;
    }

    std::vector<WaterStone> waterStonesNear(const uint32_t seed, const glm::dvec2 centre, const double reach) {
        std::vector<WaterStone> out;
        const glm::ivec2 first = glm::ivec2(glm::floor((centre - reach) / PLANT_CELL)), last = glm::ivec2(glm::floor((centre + reach) / PLANT_CELL));
        for (int32_t z = first.y; z <= last.y; ++z) {
            for (int32_t x = first.x; x <= last.x; ++x) {
                for (const WaterStone &stone: placeWaterStones(seed, {x, z})) {
                    if (glm::distance(stone.at, centre) < reach) out.push_back(stone);
                }
            }
        }
        return out;
    }
} // namespace merutilm::biome
