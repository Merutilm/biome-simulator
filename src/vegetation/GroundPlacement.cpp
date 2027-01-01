//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "GroundPlacement.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string>
#include "../render/MaterialLayers.hpp"
#include "../terrain/Density.hpp"
#include "../terrain/Puddles.hpp"
#include "RuinPlacement.hpp"

namespace merutilm::biome {

    namespace {
        // m: how far away the things are seen before they sink
        constexpr float MOUND_SEEN = 21.0f, ROOTS_SEEN = 20.0f, PLATES_SEEN = 26.0f;

        // nothing stays at the foot of things where the ground is steeper
        constexpr float MOUND_STEEPEST = 0.9f;

        uint32_t hash32(uint32_t x) {
            x ^= x >> 16;
            x *= 0x7feb352du;
            x ^= x >> 15;
            x *= 0x846ca68bu;
            x ^= x >> 16;
            return x;
        }

        /** Random numbers 0 .. 1, one after the other. */
        struct Lots {
            uint32_t state;

            float next() {
                state = hash32(state + 0x9E3779B9u);
                return static_cast<float>(state >> 8) / 16777216.0f;
            }

            float between(const float low, const float high) { return glm::mix(low, high, next()); }
        };

        uint32_t hashOf(const glm::dvec3 p) {
            return hash32(static_cast<uint32_t>(static_cast<int64_t>(std::floor(p.x * 64.0))) * 0x9E3779B1u ^
                          hash32(static_cast<uint32_t>(static_cast<int64_t>(std::floor(p.z * 64.0)))));
        }

        // where the grass is so tall and dense that nobody sees what lies at a foot (GRASS_DENSITY, GRASS_HEIGHT in climate.glsl)
        bool deepGrass(const Biome biome) {
            switch (biome) {
                case Biome::RAINFOREST:
                case Biome::SAVANNA:
                case Biome::GRASSLAND:
                case Biome::LAVENDER:
                case Biome::REEDS: return true;
                default: return false;
            }
        }

        // where bare ground dries in the sun
        bool driesUp(const Biome biome) {
            switch (biome) {
                case Biome::BADLANDS:
                case Biome::RED_SAVANNA:
                case Biome::BAOBAB:
                case Biome::CACTUS_DESERT:
                case Biome::GRAVEL_DESERT:
                case Biome::DRY_FOREST:
                case Biome::MEDITERRANEAN:
                case Biome::TERRACE_STEPPE: return true;
                default: return false;
            }
        }

        // share of the ground under snow from which on it shows
        constexpr float THIN_SNOW = 0.02f;

        // m above the sea, as high as the waves of a storm wet the beach (meanDampness in near_water.glsl) and the heap is long
        constexpr float WASHED = 1.7f;

        struct Heap {
            MoundKind kind;
            uint32_t material;

            // m, of one at the foot of a trunk
            float height;
        };

        /** Whether the ground near xz (m) shows leaves between its own patches where trees stand (litter in terrain_shading.glsl). */
        bool leavesLie(const glm::dvec2 xz) { return calc::gradient_noise({static_cast<float>(xz.x / 7.0), static_cast<float>(xz.y / 7.0), 9.1f}, 107u) > 0.12f; }

        /** What gathers at the foot of things on the ground of a biome. snow: climate::snow_cover, lot: 0 .. 1, leaves: leavesLie */
        Heap heapOn(const BiomeSample &there, const float snow, const float lot, const bool leaves) {
            if (snow > 0.5f) return {MoundKind::DRIFT, MaterialLayer::SNOW, 0.20f};
            const uint32_t layer = groundLayer(there.primary);
            const float trees = BIOME_VEGETATION[static_cast<size_t>(there.primary)].trees;

            // thin snow lies on the leaves as well
            const bool strewn = leaves && snow < THIN_SNOW;
            switch (layer) {
                case MaterialLayer::SAND:
                case MaterialLayer::RED_SAND:
                case MaterialLayer::SALT:
                case MaterialLayer::SNOW: return {MoundKind::DRIFT, layer, 0.13f};
                case MaterialLayer::LITTER: return {MoundKind::LITTER, layer, 0.12f};
                case MaterialLayer::FOREST_FLOOR: return {MoundKind::LITTER, strewn ? MaterialLayer::LITTER : layer, 0.12f};
                case MaterialLayer::GRASS_GROUND:
                    // under trees the leaves gather there
                    if (trees > 0.004f && strewn) return {MoundKind::LITTER, MaterialLayer::LITTER, 0.10f};
                    return {MoundKind::GRASS, layer, 0.09f};
                case MaterialLayer::MOSS: return {MoundKind::MOSS, layer, 0.12f};
                case MaterialLayer::SOIL:
                case MaterialLayer::MUD: return {lot < 0.5f ? MoundKind::MOSS : MoundKind::LITTER, layer, 0.09f};
                default: return {MoundKind::SCREE, layer, 0.10f};
            }
        }

        /** Where the ground of two biomes lies side by side a heap is of the one whose material it has. */
        BiomeSample heapGround(BiomeSample there) {
            if (groundLayer(there.primary) != groundLayer(there.secondary)) there.blend = 0.0f;
            return there;
        }

        /**
         * GroundThing::snow of a heap. The shading adds the shares to the heights of the materials: against the one material of the
         * heap snow has to be as much ahead as beside it against that of the same biome.
         */
        uint8_t heapSnow(const BiomeSample &there, const float snow) {
            if (snow < THIN_SNOW) return 0;
            const float own = 1.0f - there.blend + heapGround(there).blend, ahead = snow - (1.0f - snow) * own;
            return static_cast<uint8_t>(127.0f * std::clamp(0.5f + 0.5f * ahead, 0.0f, 1.0f) + 0.5f);
        }

        /** Whether sand and other ground lie side by side there, in tongues that no heap of one of them follows. */
        bool sandEnds(const BiomeSample &there) {
            constexpr float TORN = 0.12f;
            const auto sandy = [](const Biome biome) { return groundLayer(biome) == MaterialLayer::SAND || groundLayer(biome) == MaterialLayer::RED_SAND; };
            return there.blend > TORN && sandy(there.primary) != sandy(there.secondary);
        }

        /** What one cell gets. */
        class CellBuilder {
            uint32_t seed;
            glm::ivec2 cell;
            climate::ClimateColumn local;
            DrawnGround ground;
            std::vector<GroundThing> out = {};

        public:
            CellBuilder(const uint32_t seed, const glm::ivec2 cell) :
                seed(seed), cell(cell), local(climate::climate_column((glm::vec2(cell) + 0.5f) * static_cast<float>(PLANT_CELL), seed)), ground(seed) {}

            std::vector<GroundThing> build() {
                for (const bool understory: {false, true}) for (const Plant &p: placePlants(seed, cell, understory)) atPlant(p);
                for (const Plant &p: placeRuins(seed, cell)) atPlant(p);
                addPlates();
                return std::move(out);
            }

        private:
            /** surface: m, of the drawn ground as in the shader of the terrain: it may lie metres above column.height, and a beach ends at 2 m */
            [[nodiscard]] BiomeSample climateAt(const calc::TerrainColumn &column, const float surface, const float up) const { return climate::sample(local, surface, up, column.water); }

            [[nodiscard]] static bool wet(const calc::TerrainColumn &column, const float y) {
                return y < Constants::SEA_LEVEL + 0.5f || (column.water.kind != calc::InlandWater::NONE && column.water.weight > 0.0f && y < column.water.level + 0.35f);
            }

            void atPlant(const Plant &p) {
                const TreeSpecies &species = defaultSpecies()[p.species];
                Lots lots = {hashOf(p.position)};
                const glm::dvec2 xz = {p.position.x, p.position.z};
                const bool tree = (species.archetype == TreeArchetype::SPACE_COLONIZATION || species.archetype == TreeArchetype::CONIFER) && species.stems == 1;
                const bool trunk = tree || species.archetype == TreeArchetype::PALM || species.archetype == TreeArchetype::CACTUS;
                const bool stone = species.archetype == TreeArchetype::ROCK, hewn = species.archetype == TreeArchetype::HEWN_STONE, log = species.archetype == TreeArchetype::LOG;
                if (p.soil == UINT32_MAX || species.seaFloor || species.afloat || !(trunk || stone || hewn || log)) return;
                const calc::TerrainColumn column = calc::terrain_column(glm::vec2(xz), seed);
                const float surface = calc::surface_height(column, seed);
                if (wet(column, surface)) return;
                const float up = 1.0f / std::sqrt(1.0f + glm::dot(p.slope, p.slope));
                const BiomeSample there = climateAt(column, surface, up);
                const float snow = climate::snow_cover(there, {xz.x, surface, xz.y}, column.water.heat), lot = lots.next();
                const Heap heap = heapOn(there, snow, lot, leavesLie(xz));

                // waves of a storm wash heaps away and darken the sand, a puddle would end at them
                const bool gathers = heap.material == MaterialLayer::SNOW || (surface > Constants::SEA_LEVEL + WASHED && !sandEnds(there));
                const auto heapAt = [&](const glm::dvec2 at) {
                    const bool lies = gathers && (heap.material == MaterialLayer::SNOW || !(calc::rain_puddle({at.x, 0, at.y}, up, 1.0f) > 0.3f));
                    return lies ? std::optional(heapOn(there, snow, lot, leavesLie(at))) : std::nullopt;
                };
                const GroundThing mound = {.position = p.position, .part = GroundPart::MOUND, .yaw = lots.next() * 6.2831853f, .mound = heap.kind,
                                           .material = heap.material, .soil = groundSoil(heapGround(there)), .variant = static_cast<uint8_t>(lots.next() * 3.999f), .seen = MOUND_SEEN,
                                           .snow = heapSnow(there, snow)};

                // snow and sand gather against everything
                const bool drift = heap.kind == MoundKind::DRIFT, hidden = !drift && deepGrass(there.blend > 0.5f ? there.secondary : there.primary);
                if (((trunk && lots.next() < (drift ? 0.9f : 0.65f)) || (stone && lots.next() < 0.88f)) && !hidden && heapAt(xz)) {
                    GroundThing around = mound;
                    around.host = p.species;
                    around.scale = p.scale;
                    around.height = heap.height * lots.between(0.6f, 1.35f);
                    around.hostVariant = p.variant;
                    addHeap(around, xz, stone ? 0.55f * heightOf(species, p) : 0.5f);
                }

                // closed snow buries them
                const bool buried = p.snow > 63;
                if (tree && lots.next() < 0.78f && !buried) {
                    GroundThing roots = mound;
                    roots.part = GroundPart::ROOTS;
                    roots.soil = groundSoil(there);
                    roots.yaw = p.yaw;
                    roots.host = p.species;
                    roots.scale = p.scale;
                    roots.hostVariant = p.variant;
                    roots.seen = ROOTS_SEEN;
                    roots.material = species.material;
                    roots.tint = p.tint;
                    roots.damp = p.damp;
                    roots.snow = p.snow;
                    roots.frozen = p.frozen;
                    add(roots, xz, {1, 0}, 2.1f, 2.1f, 0.10f);
                }

                // both sides of a log, the edges of a hewn stone
                if (log) {
                    mesh::Rng rng(mesh::seedOf(seed, p.species, p.variant));
                    const float length = rng.uniform(species.height.x, species.height.y), radius = length * rng.uniform(0.035f, 0.05f), bend = rng.uniform(-0.06f, 0.06f) * length;
                    for (uint32_t k = 0; k < 7; ++k) {
                        const float u = (static_cast<float>(k) + lots.next()) / 7.0f, side = lots.next() < 0.5f ? -1.0f : 1.0f;
                        const glm::vec2 at = {(u - 0.5f) * length, bend * 4.0f * u * (1.0f - u) + side * radius * lots.between(0.8f, 1.15f)};
                        if (lots.next() < 0.75f) atFoot(mound, heapAt, p, at * p.scale, lots.between(0.22f, 0.5f), heap.height * lots.between(0.5f, 1.1f), lots);
                    }
                }

                // lintels lie on other stones
                if (hewn && p.position.y < surface + 0.3f) {
                    const glm::vec2 half = 0.5f * species.footprint * p.scale;
                    for (uint32_t k = 0; k < 8; ++k) {
                        const bool broad = k % 4 < 2;
                        const float side = k < 4 ? -1.0f : 1.0f, along = lots.between(k % 2 == 0 ? -0.95f : 0.1f, k % 2 == 0 ? -0.1f : 0.95f);
                        const glm::vec2 at = broad ? glm::vec2(along * half.x, side * half.y) : glm::vec2(side * half.x, along * half.y);
                        if (lots.next() < 0.7f) atFoot(mound, heapAt, p, at, lots.between(0.2f, 0.45f), heap.height * lots.between(0.7f, 1.5f), lots);
                    }
                }
            }

            /** A heap (m) at a place in the frame of a plant. heapAt: what gathers at a place in the world, if anything */
            template<typename HeapAt>
            void atFoot(const GroundThing &like, const HeapAt &heapAt, const Plant &p, const glm::vec2 at, const float radius, const float height, Lots &lots) {
                const float c = std::cos(p.yaw), s = std::sin(p.yaw);
                GroundThing heap = like;
                heap.yaw = lots.next() * 6.2831853f;
                heap.scale = radius;
                heap.height = height;
                heap.variant = static_cast<uint8_t>(lots.next() * 3.999f);
                const glm::dvec2 xz = glm::dvec2(p.position.x, p.position.z) + glm::dvec2(c * at.x + s * at.y, -s * at.x + c * at.y);
                const std::optional<Heap> there = heapAt(xz);
                if (!there) return;
                heap.mound = there->kind;
                heap.material = there->material;
                addHeap(heap, xz, radius);
            }

            /** m, as its mesh has it. */
            [[nodiscard]] float heightOf(const TreeSpecies &species, const Plant &p) const {
                mesh::Rng rng(mesh::seedOf(seed, p.species, p.variant));
                return rng.uniform(species.height.x, species.height.y) * p.scale;
            }

            /** Lays a heap on the ground, whose folds it follows. foot: m, about the radius of what stands there */
            bool addHeap(GroundThing thing, const glm::dvec2 xz, const float foot) {
                const std::optional<GroundPatch> patch = ground.patch(xz, {1, 0}, 1.3f, 1.3f);
                if (!patch || glm::length(patch->slope) > MOUND_STEEPEST) return false;
                const std::optional<GroundRelief> relief = ground.relief(xz, patch->slope, foot + MOUND_REACH);
                if (!relief) return false;
                thing.position = {xz.x, ground.height(xz), xz.y};
                thing.ground = {static_cast<float>(thing.position.y), patch->slope};
                thing.relief = *relief;
                out.push_back(thing);
                return true;
            }

            /** Lays a thing on the ground, unless that is too uneven (error: m). axis, reach, across: DrawnGround::patch */
            bool add(GroundThing thing, const glm::dvec2 xz, const glm::vec2 axis, const float reach, const float across, const float error) {
                const std::optional<GroundPatch> patch = ground.patch(xz, axis, reach, across);
                if (!patch || patch->error > error) return false;
                thing.position = {xz.x, patch->level, xz.y};
                thing.ground = *patch;
                out.push_back(thing);
                return true;
            }

            /** Dried puddles: where the next rain makes one again. */
            void addPlates() {
                constexpr uint32_t GRID = 16;
                constexpr double STEP = PLANT_CELL / GRID;
                std::vector<glm::dvec2> taken;
                for (uint32_t k = 0; k < GRID * GRID; ++k) {
                    Lots lots = {hash32(static_cast<uint32_t>(cell.x) * 0x9E3779B1u ^ hash32(static_cast<uint32_t>(cell.y) * 1024u + k) ^ seed ^ 0x4D554421u)};
                    const glm::dvec2 at = glm::dvec2(cell) * PLANT_CELL + (glm::dvec2(k % GRID, k / GRID) + glm::dvec2(lots.next(), lots.next())) * STEP;
                    const bool near = std::ranges::any_of(taken, [&at](const glm::dvec2 other) { return glm::distance(other, at) < 6.0; });

                    // cheapest first: the noise of the puddles
                    if (near || taken.size() >= 8 || calc::rain_puddle({at.x, 0, at.y}, 1.0f, 1.0f) < 0.5f) continue;
                    if (addPlatesAt(at, lots)) taken.push_back(at);
                }
            }

            bool addPlatesAt(const glm::dvec2 at, Lots &lots) {
                const calc::TerrainColumn column = calc::terrain_column(glm::vec2(at), seed);
                const float dx = ground.height(at + glm::dvec2(1, 0)) - ground.height(at - glm::dvec2(1, 0)), dz = ground.height(at + glm::dvec2(0, 1)) - ground.height(at - glm::dvec2(0, 1));
                const float up = 2.0f / std::sqrt(4.0f + dx * dx + dz * dz);

                // NaN: neither
                if (!(calc::rain_puddle({at.x, 0, at.y}, up, 1.0f) > 0.35f)) return false;
                const float surface = calc::surface_height(column, seed);
                const BiomeSample there = climateAt(column, surface, up);
                if (!driesUp(there.primary) || wet(column, surface)) return false;
                return up > 0.985f && add({.part = GroundPart::MUD_PLATES, .yaw = lots.next() * 6.2831853f, .scale = lots.between(0.75f, 1.25f), .material = MaterialLayer::CRACKED,
                            .soil = groundSoil(there), .variant = static_cast<uint8_t>(lots.next() * 3.999f), .seen = PLATES_SEEN},
                           at, {1, 0}, 1.6f, 1.6f, 0.03f);
            }
        };
    } // namespace

    float DrawnGround::corner(const glm::ivec2 at) {
        const uint64_t key = static_cast<uint64_t>(static_cast<uint32_t>(at.x)) << 32 | static_cast<uint32_t>(at.y);
        const auto known = corners.find(key);
        if (known != corners.end()) return known->second;
        const float height = cornerOf(calc::terrain_column(glm::vec2(at) * Constants::BASE_VOXEL, seed), seed);
        corners.emplace(key, height);
        return height;
    }

    float DrawnGround::cornerOf(const calc::TerrainColumn &column, const uint32_t seed) {
        constexpr float VOXEL = Constants::BASE_VOXEL;
        const float ground = calc::surface_height(column, seed);
        const float low = std::floor(ground / VOXEL) * VOXEL;

        // the voxel around the surface: rock below, air above
        const float below = calc::terrain_density(column, low, seed), above = calc::terrain_density(column, low + VOXEL, seed);
        return below > 0.0f && above <= 0.0f ? low + VOXEL * below / (below - above) : std::numeric_limits<float>::quiet_NaN();
    }

    float DrawnGround::height(const glm::dvec2 xz) {
        const glm::dvec2 cell = glm::floor(xz / static_cast<double>(Constants::BASE_VOXEL));
        const glm::vec2 f = xz / static_cast<double>(Constants::BASE_VOXEL) - cell;
        const glm::ivec2 at = cell;
        return glm::mix(glm::mix(corner(at), corner(at + glm::ivec2(1, 0)), f.x), glm::mix(corner(at + glm::ivec2(0, 1)), corner(at + glm::ivec2(1, 1)), f.x), f.y);
    }

    std::optional<GroundPatch> DrawnGround::patch(const glm::dvec2 centre, const glm::vec2 axis, const float reach, const float across) {
        constexpr int32_t HALF = 2, TERMS = 6;
        struct Sample {
            glm::vec2 offset;
            float height;
        };
        std::vector<Sample> samples;
        const glm::vec2 beside = {-axis.y, axis.x};
        const float middle = height(centre);
        for (int32_t j = -HALF; j <= HALF; ++j) {
            for (int32_t i = -HALF; i <= HALF; ++i) {
                const glm::vec2 o = axis * (reach * static_cast<float>(i) / HALF) + beside * (across * static_cast<float>(j) / HALF);
                samples.push_back({o, height(centre + glm::dvec2(o)) - middle});
            }
        }
        if (std::ranges::any_of(samples, [](const Sample &s) { return !std::isfinite(s.height); })) return std::nullopt;

        // least squares: normal equations, solved by elimination (they are positive definite)
        std::array<std::array<double, TERMS + 1>, TERMS> m = {};
        for (const auto &[o, y]: samples) {
            const std::array<double, TERMS> terms = {1.0, o.x, o.y, o.x * o.x, o.y * o.y, o.x * o.y};
            for (int32_t r = 0; r < TERMS; ++r) {
                for (int32_t c = 0; c < TERMS; ++c) m[r][c] += terms[r] * terms[c];
                m[r][TERMS] += terms[r] * y;
            }
        }
        for (int32_t k = 0; k < TERMS; ++k) {
            for (int32_t r = 0; r < TERMS; ++r) {
                const double factor = r == k ? 0.0 : m[r][k] / m[k][k];
                for (int32_t c = k; c <= TERMS; ++c) m[r][c] -= factor * m[k][c];
            }
        }
        const auto term = [&m](const int32_t k) { return static_cast<float>(m[k][TERMS] / m[k][k]); };
        GroundPatch patch = {middle + term(0), {term(1), term(2)}, {term(3), term(4), term(5)}};
        for (const auto &[o, y]: samples) patch.error = std::max(patch.error, std::abs(patch.height(o) - middle - y));
        return patch;
    }

    void GroundRelief::set(const glm::ivec2 corner, const float above) {
        const int32_t k = corner.y * ACROSS + corner.x;
        const auto steps = static_cast<uint32_t>(std::clamp(PLANE + static_cast<int32_t>(std::lround(above / STEP)), 8, 1023));
        uint32_t &word = heights[k / 3];
        word = (word & ~(1023u << 10 * (k % 3))) | steps << 10 * (k % 3);
    }

    float GroundRelief::at(const glm::ivec2 corner) const {
        const int32_t k = corner.y * ACROSS + corner.x;
        return STEP * static_cast<float>(static_cast<int32_t>(heights[k / 3] >> 10 * (k % 3) & 1023u) - PLANE);
    }

    float GroundRelief::height(const glm::vec2 o) const {
        const glm::vec2 place = (o + middle) / Constants::BASE_VOXEL;
        const glm::ivec2 cell = glm::clamp(glm::ivec2(glm::floor(place)), 0, ACROSS - 2);
        const glm::vec2 f = place - glm::vec2(cell);
        return glm::mix(glm::mix(at(cell), at(cell + glm::ivec2(1, 0)), f.x), glm::mix(at(cell + glm::ivec2(0, 1)), at(cell + glm::ivec2(1, 1)), f.x), f.y);
    }

    std::optional<GroundRelief> DrawnGround::relief(const glm::dvec2 centre, const glm::vec2 slope, const float reach) {
        constexpr double VOXEL = Constants::BASE_VOXEL;
        const glm::ivec2 first = glm::ivec2(glm::floor(centre / VOXEL)) - GroundRelief::BEFORE;
        GroundRelief relief = {.middle = glm::vec2(centre - glm::dvec2(first) * VOXEL)};
        const float level = height(centre);
        bool whole = std::isfinite(level);
        for (int32_t k = 0; k < GroundRelief::ACROSS * GroundRelief::ACROSS; ++k) {
            const glm::ivec2 at = {k % GroundRelief::ACROSS, k / GroundRelief::ACROSS};
            const glm::vec2 o = glm::vec2(at) * Constants::BASE_VOXEL - relief.middle;
            const float above = corner(first + at) - level - glm::dot(slope, o);

            // a corner of a voxel that the heap touches
            const bool under = glm::length(glm::max(glm::abs(o) - Constants::BASE_VOXEL, 0.0f)) < reach;
            whole &= !under || std::isfinite(above);
            relief.set(at, std::isfinite(above) ? above : 0.0f);
        }
        return whole ? std::optional(relief) : std::nullopt;
    }

    uint32_t groundSoil(const BiomeSample &there) {
        const float moss = glm::smoothstep(0.35f, 0.75f, there.humidity) * glm::smoothstep(-2.0f, 6.0f, there.temperature);
        const auto level = [](const float share) { return static_cast<uint32_t>(std::clamp(share, 0.0f, 1.0f) * 63.0f + 0.5f); };
        return static_cast<uint32_t>(there.primary) | static_cast<uint32_t>(there.secondary) << 6 | level(there.blend) << 12 | level(moss) << 18;
    }

    uint32_t groundLayer(const Biome biome) {
        switch (biome) {
            case Biome::OCEAN:
            case Biome::COAST:
            case Biome::CORAL_COAST:
            case Biome::BLACK_BEACH:
            case Biome::DUNES:
            case Biome::DESERT: return MaterialLayer::SAND;
            case Biome::CANYON: return MaterialLayer::RED_SAND;
            case Biome::CONIFEROUS:
            case Biome::REDWOOD:
            case Biome::SNOWY_TAIGA: return MaterialLayer::FOREST_FLOOR;
            case Biome::RAINFOREST:
            case Biome::AUTUMN:
            case Biome::BIRCH:
            case Biome::GINKGO:
            case Biome::DRY_FOREST:
            case Biome::CLOUD_FOREST:
            case Biome::BAMBOO: return MaterialLayer::LITTER;
            case Biome::FLOWER_MEADOW:
            case Biome::HEATH:
            case Biome::TERRACE_STEPPE:
            case Biome::MEDITERRANEAN:
            case Biome::KARST:
            case Biome::REEDS:
            case Biome::OASIS:
            case Biome::SAVANNA:
            case Biome::TEMPERATE_FOREST:
            case Biome::GRASSLAND:
            case Biome::CHERRY:
            case Biome::LAVENDER:
            case Biome::TUNDRA: return MaterialLayer::GRASS_GROUND;
            case Biome::GLACIER:
            case Biome::ICE_SHELF:
            case Biome::SNOW: return MaterialLayer::SNOW;
            case Biome::SALT_FLAT:
            case Biome::HOT_SPRINGS: return MaterialLayer::SALT;
            case Biome::VOLCANIC: return MaterialLayer::CINDERS;
            case Biome::MOSS_TUNDRA:
            case Biome::MOSS_FOREST:
            case Biome::TEMPERATE_RAINFOREST:
            case Biome::PEAT_BOG: return MaterialLayer::MOSS;
            case Biome::SWAMP:
            case Biome::MANGROVE: return MaterialLayer::MUD;
            case Biome::ALPINE: return MaterialLayer::SCREE;
            case Biome::POLAR_DESERT: return MaterialLayer::GRAVEL;
            case Biome::GRAVEL_DESERT: return MaterialLayer::PEBBLES;
            case Biome::BADLANDS:
            case Biome::RED_SAVANNA: return MaterialLayer::LATERITE;
            case Biome::BAOBAB:
            case Biome::CACTUS_DESERT: return MaterialLayer::CRACKED;
            default: return MaterialLayer::SOIL;
        }
    }

    std::vector<GroundThing> placeGroundThings(const uint32_t seed, const glm::ivec2 cell) { return CellBuilder(seed, cell).build(); }
} // namespace merutilm::biome
