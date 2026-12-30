//
// Created by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "CavePlacement.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include "../terrain/CaveBiome.hpp"
#include "../terrain/Density.hpp"
#include "../terrain/TerrainLayout.hpp"

namespace merutilm::biome {

    namespace {
        constexpr uint32_t CELLS = Constants::CHUNK_CELLS;  // LOD-0 voxels per placement cell edge
        constexpr float VOXEL = Constants::BASE_VOXEL;
        constexpr uint32_t BELOW = 16;                      // voxels under the cell searched for floors (32 m)
        static_assert(CAVE_CELL == CELLS * VOXEL);

        // rock above a cave (m): nothing grows in open entrances
        constexpr float MIN_COVER = 8.0f;

        float unit(const uint32_t h) { return static_cast<float>(h >> 8) * (1.0f / 16777216.0f); }

        /**
         * Density at the corners of the LOD-0 voxels, interpolated in between: follows the drawn mesh (which only knows
         * these corners), not the finer density. Nothing hangs in the air beside it.
         */
        struct DensityGrid {
            static constexpr int32_t NX = CELLS + 1, NY = CELLS + BELOW + 1;
            glm::vec3 origin;
            std::vector<float> values;
            std::vector<float> heights; // base height per column

            DensityGrid(const uint32_t seed, const glm::ivec3 cell) :
                origin(glm::vec3(cell) * CAVE_CELL - glm::vec3(0, BELOW * VOXEL, 0)), values(NX * NX * NY),
                heights(NX * NX) {
                for (int32_t z = 0; z < NX; ++z) {
                    for (int32_t x = 0; x < NX; ++x) {
                        const glm::vec3 foot = origin + glm::vec3(x, 0, z) * VOXEL;
                        const calc::TerrainColumn column = calc::terrain_column({foot.x, foot.z}, seed);

                        // below an overhanging cliff is outside, and so is the first part of an entrance
                        const bool outside = column.cliff.rise > 0.0f && column.cliff.line.distance < calc::CLIFF_REACH;
                        heights[z * NX + x] = outside ? column.cliff.low : column.height;
                        for (int32_t y = 0; y < NY; ++y) {
                            values[(z * NX + x) * NY + y] = calc::terrain_density(column, foot.y + y * VOXEL, seed);
                        }
                    }
                }
            }

            [[nodiscard]] float at(const glm::vec3 p) const {
                const glm::vec3 q = glm::clamp((p - origin) / VOXEL, glm::vec3(0), glm::vec3(NX - 1.001f, NY - 1.001f, NX - 1.001f));
                const glm::ivec3 i = q;
                const glm::vec3 f = q - glm::vec3(i);
                const auto v = [&](const int32_t dx, const int32_t dy, const int32_t dz) {
                    return values[((i.z + dz) * NX + i.x + dx) * NY + i.y + dy];
                };
                const auto layer = [&](const int32_t dy) {
                    return glm::mix(glm::mix(v(0, dy, 0), v(1, dy, 0), f.x), glm::mix(v(0, dy, 1), v(1, dy, 1), f.x), f.z);
                };
                return glm::mix(layer(0), layer(1), f.y);
            }

            /** Surface normal at p, out of the rock. */
            [[nodiscard]] glm::vec3 normal(const glm::vec3 p) const {
                constexpr float E = 1.0f;
                const glm::vec3 g = {at(p + glm::vec3(E, 0, 0)) - at(p - glm::vec3(E, 0, 0)),
                                     at(p + glm::vec3(0, E, 0)) - at(p - glm::vec3(0, E, 0)),
                                     at(p + glm::vec3(0, 0, E)) - at(p - glm::vec3(0, 0, E))};
                return -g / std::max(glm::length(g), 1e-6f);
            }

            /** rootDepth on a level surface. up: 1 ceiling, -1 floor */
            [[nodiscard]] float rootDepth(const glm::vec3 p, const float r, const float up) const {
                return rootDepth(p, r, glm::vec3(0, up, 0), glm::vec3(1, 0, 0));
            }

            /**
             * How deep a root of radius r at p must go into the rock (along into) until its whole rim is covered;
             * negative where the rock is too steep or too thin for it. side: across into, both of length 1.
             */
            [[nodiscard]] float rootDepth(const glm::vec3 p, const float r, const glm::vec3 into, const glm::vec3 side) const {
                constexpr float COVER = 0.15f; // the mesh cuts corners of the interpolated surface
                const glm::vec3 other = glm::cross(side, into);
                for (const float depth: {0.1f, 0.25f, 0.45f, 0.7f, 1.0f, 1.5f, 2.2f, 3.0f}) {
                    // only the wide ones reach deeper
                    if (depth > 1.0f && depth > r) return -1.0f;

                    const glm::vec3 c = p + into * depth;
                    bool covered = at(c) > 0.0f;
                    for (const glm::vec3 d: {side, -side, other, -other}) covered = covered && at(c + d * (r * 1.3f)) > 0.0f;
                    if (covered) return depth + COVER + 0.5f * r;
                }
                return -1.0f;
            }

            /** Height of the surface between a solid point (y = solid) and an open one on the same vertical line. */
            [[nodiscard]] float surface(const float x, const float z, float solid, float open) const {
                for (uint32_t i = 0; i < 8; ++i) {
                    const float mid = 0.5f * (solid + open);
                    (at({x, mid, z}) > 0.0f ? solid : open) = mid;
                }
                return 0.5f * (solid + open);
            }
        };

        /** Open stretch of a vertical line; floor is NaN when it lies deeper than the grid. */
        struct CaveGap {
            float ceiling;
            float floor;
        };

        /** The gaps under the ceilings of the vertical line at (x, z), top down, ceilings between yMin and yMax only. */
        std::vector<CaveGap> findCaveGaps(const DensityGrid &grid, const float x, const float z, const float yMin,
                                          const float yMax) {
            constexpr float STEP = 1.0f;
            std::vector<CaveGap> gaps;
            bool solid = grid.at({x, yMax, z}) > 0.0f;
            bool inGap = false; // below a ceiling of this cell (not of the one above)
            for (float y = yMax - STEP; y >= grid.origin.y; y -= STEP) {
                const bool here = grid.at({x, y, z}) > 0.0f;
                if (solid && !here && y + STEP > yMin) {
                    gaps.push_back({grid.surface(x, z, y + STEP, y), std::nanf("")});
                    inGap = true;
                } else if (!solid && here && inGap) {
                    gaps.back().floor = grid.surface(x, z, y, y + STEP);
                    inGap = false;
                }
                solid = here;
            }
            return gaps;
        }

        /** Open height above a floor point, up to most (m); above the grid the density itself. */
        float headroom(const DensityGrid &grid, const glm::vec3 floor, const float most, const uint32_t seed) {
            constexpr float STEP = 1.0f;
            const float top = grid.origin.y + static_cast<float>(DensityGrid::NY - 1) * VOXEL;
            float free = STEP;
            while (free < most) {
                const glm::vec3 p = floor + glm::vec3(0, free + STEP, 0);
                if ((p.y < top ? grid.at(p) : calc::terrain_density(p, seed)) > 0.0f) return free;
                free += STEP;
            }
            return most;
        }

        /** The rock ends at least radius away from p to all sides. */
        bool roomy(const DensityGrid &grid, const glm::vec3 p, const float radius) {
            return std::ranges::all_of(std::array{glm::vec2(1, 0), glm::vec2(-1, 0), glm::vec2(0, 1), glm::vec2(0, -1)}, [&](const glm::vec2 d) {
                return grid.at(p + glm::vec3(d.x, 0, d.y) * radius) <= 0.0f;
            });
        }

        /** What one cell holds, and the shares of the biomes in it. */
        struct CavePlacer {
            uint32_t seed;
            glm::ivec3 cell;
            glm::vec3 lo;
            DensityGrid grid;
            climate::ClimateColumn climate;
            std::vector<CaveObject> out;

            CavePlacer(const uint32_t seed, const glm::ivec3 cell) :
                seed(seed), cell(cell), lo(glm::vec3(cell) * CAVE_CELL), grid(seed, cell),
                climate(climate::climate_column({lo.x + 0.5f * CAVE_CELL, lo.z + 0.5f * CAVE_CELL}, seed)) {}

            [[nodiscard]] float ground(const float x, const float z) const {
                const glm::ivec2 column = glm::ivec2((glm::vec2(x, z) - glm::vec2(lo.x, lo.z)) / VOXEL);
                return grid.heights[column.y * DensityGrid::NX + column.x];
            }

            [[nodiscard]] CaveShares shares(const glm::vec3 p, const float ground) const {
                return climate::cave_shares(p, ground - p.y, climate::cave_surroundings(climate, ground), seed);
            }

            void placeDripstones(float x, float z, uint32_t h);
            template<typename Random>
            void growDripstones(float x, float z, const CaveGap &gap, float surface, Random &next);
            template<typename F>
            void forEachSurface(float x, float z, const F &f) const;
            void placeStanding(float x, float z, uint32_t h);
            [[nodiscard]] float mostOf(CaveBiome biome) const;
            void placeOnWalls(float across, float y, bool alongX, uint32_t h);
            void placeBasalt();
            void placeMine();
            void placeMineWork(const calc::MineSite &site, float along, float across, float floor, float turn, bool rails, float grade, uint32_t h);
        };

        void CavePlacer::placeDripstones(const float x, const float z, uint32_t h) {
            const auto next = [&h] { return unit(h = calc::hash_lattice({static_cast<int32_t>(h), 1, 2}, 3u)); };
            const float surface = ground(x, z);
            for (const CaveGap &gap: findCaveGaps(grid, x, z, lo.y, lo.y + CAVE_CELL)) growDripstones(x, z, gap, surface, next);
        }

        /** The dripstones between one ceiling and its floor. surface: height of the ground above, next: random numbers. */
        template<typename Random>
        void CavePlacer::growDripstones(const float x, const float z, const CaveGap &gap, const float surface, Random &next) {
            constexpr float MIN_GAP = 1.5f, MAX_GAP = 60.0f, MAX_LENGTH = 6.0f;
            const glm::vec3 ceiling = {x, gap.ceiling, z};
            const bool floored = !std::isnan(gap.floor);
            const float height = floored ? gap.ceiling - gap.floor : MAX_GAP;
            if (height < MIN_GAP || surface - gap.ceiling < MIN_COVER) return;

            // groups: dense where the water comes through, bare rock in between
            const CaveShares cave = shares(ceiling, surface);
            const float limestone = calc::limestone_weight(ceiling) *
                                    (cave[CaveBiome::DRIPSTONE] + 0.6f * cave[CaveBiome::HALL] + 0.35f * cave[CaveBiome::MUSHROOM] + 0.5f * cave[CaveBiome::MINE] + 0.15f * cave[CaveBiome::CRYSTAL]);
            const float ice = cave[CaveBiome::ICE];
            if (cave[CaveBiome::MINE] > 0.0f && calc::mine_density(calc::mine_at({x, z}, seed), gap.ceiling, 0.5f * calc::MINE_DEPTH, 0.0f) < 1.0f) return;
            const float growth = (calc::cave_wetness(ceiling, seed) * limestone + ice) *
                                 glm::smoothstep(-0.15f, 0.25f, calc::gradient_noise(ceiling / 8.0f, seed + 151u));

            // 1: level ceiling
            const float slope = -grid.normal(ceiling).y;
            if (next() >= growth || slope < 0.5f) return;
            const bool frozen = ice > 0.0f && next() < ice / (ice + limestone);

            // the oldest and largest stand in the vast halls
            const float grandeur = 1.0f + 2.5f * cave[CaveBiome::HALL];

            const auto add = [&](const glm::vec3 p, const CaveSpecies kind, const float length, const float radius,
                                 const float sink) {
                const float up = kind == CaveSpecies::STALACTITE ? 1.0f : -1.0f;
                out.push_back({.position = glm::dvec3(p.x, p.y + up * sink, p.z),
                               .kind = frozen ? static_cast<CaveSpecies>(static_cast<uint32_t>(kind) + static_cast<uint32_t>(CaveSpecies::ICICLE)) : kind,
                               .length = length + sink,
                               .radius = radius,
                               .yaw = next() * 6.2831853f,
                               .tint = 0.85f + 0.3f * next(),
                               .variant = static_cast<uint8_t>(next() * 4.0f)});
            };
            const float a = next();
            const float longest = MAX_LENGTH * grandeur;
            const float hanging = longest * (1.0f - std::exp(-height * (0.05f + 0.55f * a * a) / longest));
            const float standing = hanging * (0.3f + 0.5f * next());
            const glm::vec3 floor = {x, gap.floor, z};
            const float floorSlope = floored ? grid.normal(floor).y : 0.0f;
            // met in the middle, or old enough to have: some of the pairs in lower rooms
            const bool grown = height < 12.0f * grandeur && next() < 0.18f;
            if (floorSlope > 0.5f && (grown || hanging + standing >= height * 0.85f)) {
                const float r = 0.12f + height * (0.04f + 0.05f * next());
                const float top = grid.rootDepth(ceiling, r, 1.0f), foot = grid.rootDepth(floor, r, -1.0f);
                if (top >= 0.0f && foot >= 0.0f) add(floor, CaveSpecies::COLUMN, height + top, r, foot);
            } else {
                const float r = 0.04f + hanging * (0.04f + 0.08f * next());
                const float sink = grid.rootDepth(ceiling, r, 1.0f);
                if (sink < 0.0f) return;
                add(ceiling, CaveSpecies::STALACTITE, hanging, r, sink);
                if (floorSlope > 0.6f && height < 30.0f * grandeur) { // higher up the drops spray
                    const float rs = 0.08f + standing * (0.10f + 0.10f * next());
                    const float foot = grid.rootDepth(floor, rs, -1.0f);
                    if (foot >= 0.0f) add(floor, CaveSpecies::STALAGMITE, standing, rs, foot);
                }
            }
            // thin young ones around it
            const uint32_t companions = static_cast<uint32_t>(next() * 6.0f);
            for (uint32_t k = 0; k < companions; ++k) {
                const float angle = next() * 6.2831853f, reach = 0.35f + 1.3f * next();
                const glm::vec2 xz = {x + std::cos(angle) * reach, z + std::sin(angle) * reach};
                const float top = gap.ceiling + 1.2f, bottom = gap.ceiling - 1.2f;
                const glm::vec2 inside = xz - glm::vec2(lo.x, lo.z);
                const bool known = std::min(inside.x, inside.y) >= 0.0f && std::max(inside.x, inside.y) <= CAVE_CELL;
                if (known && grid.at({xz.x, top, xz.y}) > 0.0f && grid.at({xz.x, bottom, xz.y}) <= 0.0f) {
                    const glm::vec3 p = {xz.x, grid.surface(xz.x, xz.y, top, bottom), xz.y};
                    const float length = std::min(0.15f + 0.9f * next() * next(), height * 0.4f);
                    const float r = 0.02f + 0.05f * length;
                    const float depth = grid.rootDepth(p, r, 1.0f);
                    if (depth >= 0.0f) add(p, CaveSpecies::STALACTITE, length, r, depth);
                }
            }
        }

        /** f(point, up) for the floors (up = 1) and ceilings (up = -1) of the vertical line at (x, z) in the cell. */
        template<typename F>
        void CavePlacer::forEachSurface(const float x, const float z, const F &f) const {
            constexpr float STEP = 1.0f;
            bool solid = grid.at({x, lo.y, z}) > 0.0f;
            for (float y = lo.y + STEP; y <= lo.y + CAVE_CELL; y += STEP) {
                const bool here = grid.at({x, y, z}) > 0.0f;
                if (solid && !here) f(glm::vec3(x, grid.surface(x, z, y - STEP, y), z), 1.0f);
                else if (!solid && here) f(glm::vec3(x, grid.surface(x, z, y, y - STEP), z), -1.0f);
                solid = here;
            }
        }

        /** Crystals, mushrooms and boulders on the floors of the vertical line at (x, z), crystals below the ceilings. */
        void CavePlacer::placeStanding(const float x, const float z, uint32_t h) {
            const auto next = [&h] { return unit(h = calc::hash_lattice({static_cast<int32_t>(h), 1, 2}, 3u)); };
            const float surface = ground(x, z);
            const auto add = [&](const glm::vec3 p, const CaveSpecies kind, const float scale, const float root, const float rise,
                                 const float tint = 1.0f) {
                const float up = kind == CaveSpecies::HANGING_CRYSTAL ? 1.0f : -1.0f;
                const float sink = grid.rootDepth(p, root, up);
                if (sink < 0.0f) return;

                // the meshes reach a little below their root themselves
                out.push_back({.position = glm::dvec3(p.x, p.y + up * std::max(sink - rise, 0.05f), p.z),
                               .kind = kind,
                               .length = scale,
                               .radius = scale,
                               .yaw = next() * 6.2831853f,
                               .tint = tint * (0.85f + 0.3f * next()),
                               .variant = static_cast<uint8_t>(h & 3u)});
            };
            const auto grow = [&](const glm::vec3 p, const float up) {
                if (surface - p.y < MIN_COVER || up * grid.normal(p).y < 0.6f) return;
                const CaveShares cave = shares(p, surface);

                // groups: rich corners and bare floor in between
                const float group = glm::smoothstep(-0.10f, 0.25f, calc::gradient_noise(p / 13.0f, seed + 174u));
                float chance = next();
                const auto chosen = [&chance](const float probability) {
                    const bool hit = chance >= 0.0f && chance < probability;
                    chance -= probability;
                    return hit;
                };
                const float size = next();

                // boulders of the dark rocks
                const float dark = 1.0f - 0.72f * std::min(cave[CaveBiome::BASALT] + cave[CaveBiome::LAVA], 1.0f);
                if (chosen(0.40f * group * cave[CaveBiome::CRYSTAL] * (up > 0.0f ? 1.0f : 0.6f))) {
                    const float scale = 0.3f + 3.0f * size * size * size;
                    add(p, up > 0.0f ? CaveSpecies::CRYSTAL : CaveSpecies::HANGING_CRYSTAL, scale, 0.25f * scale, 0.1f * scale);
                    return;
                }
                if (up < 0.0f) return;
                if (chosen(0.075f * group * cave[CaveBiome::MUSHROOM])) {
                    // the mesh is about 10 m high, its cap about as wide
                    const float scale = std::min(0.35f + 0.85f * size, headroom(grid, p, 15.0f, seed) / 13.0f);
                    if (scale > 0.25f && roomy(grid, p + glm::vec3(0, 8.0f * scale, 0), 4.5f * scale)) add(p, CaveSpecies::MUSHROOM, scale, 0.9f * scale, 0.0f);
                } else if (chosen(0.28f * group * cave[CaveBiome::MUSHROOM])) {
                    const float scale = 0.03f + 0.17f * size * size;
                    add(p, CaveSpecies::MUSHROOM, scale, 0.9f * scale, 0.0f);
                } else if (chosen(0.05f * group * (cave[CaveBiome::GRANITE] + 0.5f * cave[CaveBiome::HALL] + 0.4f * cave[CaveBiome::LAVA]))) {
                    const float scale = 0.35f + 1.0f * size * size;
                    add(p, CaveSpecies::BOULDER, scale, 0.8f * scale, 0.6f * scale, dark);
                } else if (chosen(0.16f * group * (cave[CaveBiome::GRANITE] + 0.4f * cave[CaveBiome::BASALT] + 0.4f * cave[CaveBiome::HALL] + 0.5f * cave[CaveBiome::LAVA]))) {
                    const float scale = 0.06f + 0.16f * size;
                    add(p, CaveSpecies::BOULDER, scale, 0.8f * scale, 0.6f * scale, dark);
                }
            };
            forEachSurface(x, z, grow);
        }

        /** The largest share of a biome at some places of the cell. */
        float CavePlacer::mostOf(const CaveBiome biome) const {
            float most = 0.0f;
            for (uint32_t k = 0; k < 27; ++k) {
                const glm::vec3 p = lo + glm::vec3(k % 3, k / 3 % 3, k / 9) * (0.5f * CAVE_CELL);
                most = std::max(most, shares(p, ground(std::min(p.x, lo.x + CAVE_CELL - VOXEL), std::min(p.z, lo.z + CAVE_CELL - VOXEL)))[biome]);
            }
            return most;
        }

        /** Crystals that grow out of the walls which a level line meets, along x or along z. across: its other coordinate */
        void CavePlacer::placeOnWalls(const float across, const float y, const bool alongX, uint32_t h) {
            constexpr float STEP = 1.0f;
            const auto next = [&h] { return unit(h = calc::hash_lattice({static_cast<int32_t>(h), 1, 2}, 3u)); };
            const auto pointAt = [&](const float s) { return alongX ? glm::vec3(lo.x + s, y, across) : glm::vec3(across, y, lo.z + s); };
            const auto grow = [&](float solid, float open) {
                for (uint32_t i = 0; i < 8; ++i) {
                    const float middle = 0.5f * (solid + open);
                    (grid.at(pointAt(middle)) > 0.0f ? solid : open) = middle;
                }
                const glm::vec3 p = pointAt(std::min(0.5f * (solid + open), CAVE_CELL - 0.01f)), n = grid.normal(p);

                // floors and ceilings have their own; every wall belongs to the lines that meet it more squarely
                const float surface = ground(p.x, p.z);
                const bool own = std::abs(n.y) < 0.6f && (std::abs(n.x) > std::abs(n.z)) == alongX;
                if (!own || surface - p.y < MIN_COVER) return;
                const float group = glm::smoothstep(-0.10f, 0.25f, calc::gradient_noise(p / 13.0f, seed + 174u));
                if (next() >= 0.36f * group * shares(p, surface)[CaveBiome::CRYSTAL]) return;
                const float size = next(), scale = 0.3f + 2.4f * size * size * size;
                const glm::vec3 away = glm::normalize(glm::vec3(n.x, 0, n.z));
                const float sink = grid.rootDepth(p, 0.25f * scale, -away, glm::vec3(0, 1, 0));
                if (sink < 0.0f) return;
                out.push_back({.position = glm::dvec3(p - away * std::max(sink - 0.1f * scale, 0.05f)),
                                .kind = CaveSpecies::WALL_CRYSTAL,
                                .length = scale,
                                .radius = scale,
                                .yaw = std::atan2(-away.z, away.x),
                                .tint = 0.85f + 0.3f * next(),
                                .variant = static_cast<uint8_t>(h & 3u)});
            };
            bool solid = grid.at(pointAt(0.0f)) > 0.0f;
            for (float s = STEP; s <= CAVE_CELL; s += STEP) {
                const bool here = grid.at(pointAt(s)) > 0.0f;
                if (solid && !here) grow(s - STEP, s);
                else if (!solid && here) grow(s, s - STEP);
                solid = here;
            }
        }

        /**
         * Fields of basalt columns: patches of 19 on a lattice that runs through the whole world, so that they join without
         * gaps. Knee-high in the open, taller than a person where they stand at a wall.
         */
        void CavePlacer::placeBasalt() {
            const auto basalt = [&](const glm::vec3 p) { return shares(p, ground(std::min(p.x, lo.x + CAVE_CELL - VOXEL), std::min(p.z, lo.z + CAVE_CELL - VOXEL)))[CaveBiome::BASALT]; };
            if (mostOf(CaveBiome::BASALT) < 0.2f) return;

            // steps from patch to patch, in m
            constexpr double PITCH = BASALT_PITCH;
            constexpr glm::dvec2 A = {4.0 * PITCH, -1.7320508075688772 * PITCH}, B = {3.5 * PITCH, 2.598076211353316 * PITCH};
            constexpr double AREA = A.x * B.y - A.y * B.x;
            const glm::dvec2 corner = glm::dvec2(cell.x, cell.z) * static_cast<double>(CAVE_CELL);
            const auto steps = [&](const glm::dvec2 p) { return glm::dvec2(p.x * B.y - p.y * B.x, A.x * p.y - A.y * p.x) / AREA; };
            glm::dvec2 first(1e300), last(-1e300);
            for (uint32_t k = 0; k < 4; ++k) {
                const glm::dvec2 at = steps(corner + glm::dvec2(k & 1, k >> 1) * static_cast<double>(CAVE_CELL));
                first = glm::min(first, at);
                last = glm::max(last, at);
            }
            const auto patch = [&](const int32_t i, const int32_t j) {
                const glm::dvec2 at = A * static_cast<double>(i) + B * static_cast<double>(j);
                const glm::dvec2 within = at - corner;
                if (std::min(within.x, within.y) < 0.0 || std::max(within.x, within.y) >= CAVE_CELL) return;
                const uint32_t h = calc::hash_lattice({i, cell.y, j}, seed + 176u);
                forEachSurface(static_cast<float>(at.x), static_cast<float>(at.y), [&](const glm::vec3 p, const float up) {
                    if (up < 0.0f || ground(p.x, p.z) - p.y < MIN_COVER || grid.normal(p).y < 0.78f || basalt(p) < 0.5f) return;
                    const float field = calc::gradient_noise(p / 17.0f, seed + 177u);
                    if (field < -0.12f) return;

                    // its rim must not hang in the air
                    for (uint32_t k = 0; k < 6; ++k) {
                        const float a = static_cast<float>(k) * 1.0471976f;
                        if (grid.at(p + glm::vec3(1.8f * std::cos(a), -1.3f, 1.8f * std::sin(a))) <= 0.0f) return;
                    }
                    const bool atWall = !roomy(grid, p + glm::vec3(0, 2.0f, 0), 2.0f);
                    const float height = atWall ? 1.6f + 2.4f * unit(h) : 0.55f + 0.5f * glm::smoothstep(-0.12f, 0.3f, field);
                    out.push_back({.position = {at.x, p.y - 0.05f, at.y},
                                   .kind = CaveSpecies::BASALT_COLUMNS,
                                   .length = height,
                                   .radius = 1.0f,
                                   .yaw = static_cast<float>(h % 6u) * 1.0471976f,
                                   .tint = 1.0f,
                                   .variant = static_cast<uint8_t>(h >> 5 & 3u)});
                });
            };
            for (int32_t j = static_cast<int32_t>(std::floor(first.y)); j <= static_cast<int32_t>(std::ceil(last.y)); ++j) {
                for (int32_t i = static_cast<int32_t>(std::floor(first.x)); i <= static_cast<int32_t>(std::ceil(last.x)); ++i) patch(i, j);
            }
        }
        /**
         * What stands on one step (RAIL_LENGTH m) of a passage. along, across: its middle in the mine, turn: rad, of the passage
         * against the drifts, grade: its rise per m.
         */
        void CavePlacer::placeMineWork(const calc::MineSite &site, const float along, const float across, const float floor, const float turn,
                                       const bool rails, const float grade, uint32_t h) {
            const glm::vec2 xz = site.at(along, across), within = xz - glm::vec2(lo.x, lo.z);
            if (std::min(within.x, within.y) < 0.0f || std::max(within.x, within.y) >= CAVE_CELL || floor < lo.y || floor >= lo.y + CAVE_CELL) return;
            const auto next = [&h] { return unit(h = calc::hash_lattice({static_cast<int32_t>(h), 1, 2}, 3u)); };
            const float yaw = -std::atan2(site.way.y, site.way.x) - turn;
            const glm::vec2 way = {std::cos(yaw), -std::sin(yaw)}, side = {-way.y, way.x};

            // the density itself: the grid of the cell does not know what lies beyond it
            const auto rock = [&](const float ahead, const float aside, const float up) {
                const glm::vec2 q = xz + way * ahead + side * aside;
                return calc::terrain_density({q.x, floor + grade * ahead + up, q.y}, seed) > 0.0f;
            };
            const auto floored = [&](const float ahead) { return rock(ahead, 0.0f, -0.4f) && !rock(ahead, 0.0f, 0.6f); };
            if (!floored(0.0f)) return;
            const auto add = [&](const CaveSpecies kind, const float sink, const float scale = 1.0f, const float ahead = 0.0f, const float aside = 0.0f, const float turned = 0.0f) {
                const glm::vec2 q = xz + way * ahead + side * aside;
                const glm::vec3 p = {q.x, floor + grade * ahead - sink, q.y}, inner = p - lo;

                // the mesh knows only the corners of the voxels: beside a cave its floor may lie deeper
                if (std::min(inner.x, inner.z) < 0.0f || std::max(inner.x, inner.z) > CAVE_CELL || grid.at(p) < -0.03f) return;
                out.push_back({.position = p,
                               .kind = kind,
                               .length = scale,
                               .radius = scale,
                               .yaw = yaw + turned,
                               .tint = 0.85f + 0.3f * next(),
                               .variant = static_cast<uint8_t>(h & 3u)});
            };

            // frames only where there is a roof to hold up and walls to stand at, not in the caves that the mine broke into
            const bool walled = rock(0.0f, 2.6f, 1.0f) && rock(0.0f, -2.6f, 1.0f), roofed = walled && rock(0.0f, 0.0f, 3.6f);

            // and where an incline comes to the open: its portal
            const bool portal = walled && !roofed && grade > 0.0f;
            if ((roofed && next() < 0.86f) || portal) add(next() < 0.13f ? CaveSpecies::BROKEN_FRAME : CaveSpecies::TIMBER_FRAME, 0.02f);
            const bool laid = rails && floored(-1.9f) && floored(1.9f) && next() < 0.93f;
            if (laid) add(grade > 0.0f ? CaveSpecies::CLIMBING_RAILS : CaveSpecies::RAILS, 0.02f);
            if (laid && grade == 0.0f && next() < 0.05f) {
                add(CaveSpecies::WAGON, 0.02f, 1.0f, 1.2f);
            } else if (roofed && next() < 0.10f) {
                // stones that fell from the roof
                add(CaveSpecies::BOULDER, 0.08f, 0.10f + 0.12f * next(), next() * 2.0f, (next() < 0.5f ? -1.0f : 1.0f) * (0.75f + 0.4f * next()), 6.0f * next());
            }
        }

        /** Timber, rails and wagons in the passages of the mine that reaches into this cell. */
        void CavePlacer::placeMine() {
            const glm::vec2 middle = glm::vec2(lo.x, lo.z) + 0.5f * CAVE_CELL;
            const std::optional<calc::MineSite> site = calc::mine_in_cell(glm::ivec2(glm::floor(middle / calc::MINE_CELL)), seed);

            // m from the middle of the cell to its corners
            constexpr float REACH = 0.7072f * CAVE_CELL;
            const float away = site ? glm::distance(site->centre, middle) : 0.0f;
            if (!site || away > site->radius + REACH) return;
            const calc::Mine mine = {.radius = site->radius, .dice = site->dice};
            const float spacing = calc::mine_spacing(site->dice), base = calc::mine_base(site->dice);
            const glm::vec2 q = middle - site->centre, at = {glm::dot(q, site->way), glm::dot(q, glm::vec2(-site->way.y, site->way.x))};
            const auto first = [](const float least, const float step) { return static_cast<int32_t>(std::ceil(least / step)); };
            const auto last = [](const float most, const float step) { return static_cast<int32_t>(std::floor(most / step)); };
            constexpr float STEP = RAIL_LENGTH;
            const auto inside = [&](const float along, const float across) { return along * along + across * across < (site->radius - 20.0f) * (site->radius - 20.0f); };

            // rad: of a drift, which winds a little
            const auto turnAt = [&](const float along, const int32_t j, const int32_t level) {
                return std::atan((calc::mine_sway(along + 1.0f, j, level) - calc::mine_sway(along - 1.0f, j, level)) * 0.5f);
            };
            for (int32_t level = first(lo.y - base, calc::MINE_LEVEL); base + calc::MINE_LEVEL * static_cast<float>(level) < lo.y + CAVE_CELL; ++level) {
                const float floor = base + calc::MINE_LEVEL * static_cast<float>(level);
                for (int32_t s = first(at.x - REACH, STEP); s <= last(at.x + REACH, STEP); ++s) {
                    const float along = (static_cast<float>(s) + 0.5f) * STEP;
                    for (int32_t j = first(at.y - REACH - 1.0f, spacing); j <= last(at.y + REACH + 1.0f, spacing); ++j) {
                        if (!calc::mine_dug(mine, last(along, calc::MINE_CROSS), j, level, false)) continue;
                        placeMineWork(*site, along, static_cast<float>(j) * spacing + calc::mine_sway(along, j, level), floor, turnAt(along, j, level), true, 0.0f,
                                      calc::hash_lattice({s, j, level}, site->dice + 1u));
                    }
                }
                for (int32_t s = first(at.y - REACH, STEP); s <= last(at.y + REACH, STEP); ++s) {
                    const float across = (static_cast<float>(s) + 0.5f) * STEP;
                    for (int32_t i = first(at.x - REACH, calc::MINE_CROSS); i <= last(at.x + REACH, calc::MINE_CROSS); ++i) {
                        if (!calc::mine_dug(mine, i, last(across, spacing), level, true)) continue;
                        placeMineWork(*site, static_cast<float>(i) * calc::MINE_CROSS, across, floor, 1.5707963f, false, 0.0f, calc::hash_lattice({s, i, level}, site->dice + 2u));
                    }
                }
            }
            for (int32_t s = first(at.x - REACH, STEP); s <= last(at.x + REACH, STEP); ++s) {
                const float along = (static_cast<float>(s) + 0.5f) * STEP, across = 0.5f * spacing;
                if (!inside(along, across) || std::abs(across - at.y) > REACH) continue;
                const float rise = base + calc::MINE_GRADE * along;
                for (int32_t k = first(lo.y - rise, calc::MINE_INCLINES); rise + calc::MINE_INCLINES * static_cast<float>(k) < lo.y + CAVE_CELL; ++k) {
                    placeMineWork(*site, along, across, rise + calc::MINE_INCLINES * static_cast<float>(k), 0.0f, true, calc::MINE_GRADE,
                                  calc::hash_lattice({s, k, 0}, site->dice + 3u));
                }
            }
        }
    } // namespace

    std::vector<CaveObject> placeCaveObjects(const uint32_t seed, const glm::ivec3 cell) {
        // candidate columns, 2.5 m apart
        constexpr int32_t PER_AXIS = 26;

        // below that only hot rock and lava
        constexpr float DEEPEST = -12000.0f;
        const glm::vec3 lo = glm::vec3(cell) * CAVE_CELL;
        const glm::vec3 middle = lo + 0.5f * CAVE_CELL;
        float mountain;
        if (lo.y < DEEPEST || lo.y > calc::base_height({middle.x, middle.z}, seed, &mountain) + CAVE_CELL) return {};
        CavePlacer placer(seed, cell);
        const bool crystals = placer.mostOf(CaveBiome::CRYSTAL) > 0.02f;
        for (int32_t j = 0; j < PER_AXIS; ++j) {
            for (int32_t i = 0; i < PER_AXIS; ++i) {
                const auto candidate = [&](const uint32_t salt, const auto &place) {
                    uint32_t h = calc::hash_lattice({cell.x * PER_AXIS + i, cell.y, cell.z * PER_AXIS + j}, seed + salt);
                    const auto next = [&h] { return unit(h = calc::hash_lattice({static_cast<int32_t>(h), 1, 2}, 3u)); };
                    const float x = lo.x + (static_cast<float>(i) + next()) * CAVE_CELL / PER_AXIS;
                    const float z = lo.z + (static_cast<float>(j) + next()) * CAVE_CELL / PER_AXIS;
                    place(x, z, h);
                };
                candidate(150u, [&](const float x, const float z, const uint32_t h) { placer.placeDripstones(x, z, h); });
                candidate(175u, [&](const float x, const float z, const uint32_t h) { placer.placeStanding(x, z, h); });
                if (!crystals) continue;

                // a level line has a height instead of one of the two coordinates
                candidate(177u, [&](const float x, const float z, const uint32_t h) { placer.placeOnWalls(z, lo.y + x - lo.x, true, h); });
                candidate(178u, [&](const float x, const float z, const uint32_t h) { placer.placeOnWalls(x, lo.y + z - lo.z, false, h); });
            }
        }
        placer.placeBasalt();
        placer.placeMine();
        return std::move(placer.out);
    }
} // namespace merutilm::biome
