//
// Created by Claude Opus 5.6 on 2026-12-26.
//

#include "DripstonePlacement.hpp"

#include <algorithm>
#include <cmath>
#include "../terrain/Density.hpp"
#include "../terrain/TerrainLayout.hpp"

namespace merutilm::biome {

    namespace {
        constexpr int CELLS = Constants::CHUNK_CELLS;  // LOD-0 voxels per placement cell edge
        constexpr float VOXEL = Constants::BASE_VOXEL;
        constexpr int BELOW = 16;                      // voxels under the cell searched for floors (32 m)
        static_assert(DRIPSTONE_CELL == CELLS * VOXEL);

        float unit(const uint32_t h) { return static_cast<float>(h >> 8) * (1.0f / 16777216.0f); }

        /**
         * Density at the corners of the LOD-0 voxels, interpolated in between: follows the drawn mesh (which only knows
         * these corners), not the finer density. Nothing hangs in the air beside it.
         */
        struct DensityGrid {
            static constexpr int NX = CELLS + 1, NY = CELLS + BELOW + 1;
            glm::vec3 origin;
            std::vector<float> values;
            std::vector<float> heights; // base height per column

            DensityGrid(const uint32_t seed, const glm::ivec3 cell) :
                origin(glm::vec3(cell) * DRIPSTONE_CELL - glm::vec3(0, BELOW * VOXEL, 0)), values(NX * NX * NY),
                heights(NX * NX) {
                for (int z = 0; z < NX; ++z) {
                    for (int x = 0; x < NX; ++x) {
                        const glm::vec3 foot = origin + glm::vec3(x, 0, z) * VOXEL;
                        const calc::TerrainColumn column = calc::terrain_column({foot.x, foot.z}, seed);

                        // below an overhanging cliff is outside, and so is the first part of an entrance
                        const bool outside = column.cliff.rise > 0.0f && column.cliff.line.distance < calc::CLIFF_REACH;
                        heights[z * NX + x] = outside ? column.cliff.low : column.height;
                        for (int y = 0; y < NY; ++y) {
                            values[(z * NX + x) * NY + y] = calc::terrain_density(column, foot.y + y * VOXEL, seed);
                        }
                    }
                }
            }

            [[nodiscard]] float at(const glm::vec3 p) const {
                const glm::vec3 q = glm::clamp((p - origin) / VOXEL, glm::vec3(0), glm::vec3(NX - 1.001f, NY - 1.001f, NX - 1.001f));
                const glm::ivec3 i = q;
                const glm::vec3 f = q - glm::vec3(i);
                const auto v = [&](const int dx, const int dy, const int dz) {
                    return values[((i.z + dz) * NX + i.x + dx) * NY + i.y + dy];
                };
                const auto layer = [&](const int dy) {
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

            /**
             * How deep a root of radius r at p must go into the rock (up: 1 ceiling, -1 floor) until its whole rim is
             * covered; negative where the rock is too steep or too thin for it.
             */
            [[nodiscard]] float rootDepth(const glm::vec3 p, const float r, const float up) const {
                constexpr float COVER = 0.15f; // the mesh cuts corners of the interpolated surface
                for (const float depth: {0.1f, 0.25f, 0.45f, 0.7f, 1.0f}) {
                    const glm::vec3 c = p + glm::vec3(0, up * depth, 0);
                    bool covered = at(c) > 0.0f;
                    for (const glm::vec2 d: {glm::vec2(1, 0), glm::vec2(-1, 0), glm::vec2(0, 1), glm::vec2(0, -1)}) {
                        covered = covered && at(c + glm::vec3(d.x, 0, d.y) * (r * 1.3f)) > 0.0f;
                    }
                    if (covered) return depth + COVER + 0.5f * r;
                }
                return -1.0f;
            }

            /** Height of the surface between a solid point (y = solid) and an open one on the same vertical line. */
            [[nodiscard]] float surface(const float x, const float z, float solid, float open) const {
                for (int i = 0; i < 8; ++i) {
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
    } // namespace

    std::vector<Dripstone> placeDripstones(const uint32_t seed, const glm::ivec3 cell) {
        constexpr int PER_AXIS = 26;              // candidate columns, 2.5 m apart
        constexpr float MIN_GAP = 1.5f, MAX_GAP = 60.0f;
        constexpr float MIN_COVER = 8.0f;         // rock above the cave (m): no dripstones in open entrances
        constexpr float MAX_LENGTH = 6.0f;
        const glm::vec3 lo = glm::vec3(cell) * DRIPSTONE_CELL;
        std::vector<Dripstone> out;
        const glm::vec3 middle = lo + 0.5f * DRIPSTONE_CELL;
        float mountain;
        // nothing to do above the ground or below the limestone (its boundary is flat within a cell)
        if (lo.y > calc::base_height({middle.x, middle.z}, seed, &mountain) + DRIPSTONE_CELL ||
            calc::limestone_weight(lo + glm::vec3(32, 64, 32)) <= 0.0f) {
            return out;
        }
        const DensityGrid grid(seed, cell);
        for (int j = 0; j < PER_AXIS; ++j) {
            for (int i = 0; i < PER_AXIS; ++i) {
                uint32_t h = calc::hash_lattice({cell.x * PER_AXIS + i, cell.y, cell.z * PER_AXIS + j}, seed + 150u);
                const auto next = [&h] { return unit(h = calc::hash_lattice({static_cast<int>(h), 1, 2}, 3u)); };
                const float x = lo.x + (static_cast<float>(i) + next()) * DRIPSTONE_CELL / PER_AXIS;
                const float z = lo.z + (static_cast<float>(j) + next()) * DRIPSTONE_CELL / PER_AXIS;
                const glm::ivec2 column = glm::ivec2((glm::vec2(x, z) - glm::vec2(lo.x, lo.z)) / VOXEL);
                const float ground = grid.heights[column.y * DensityGrid::NX + column.x];
                for (const CaveGap &gap: findCaveGaps(grid, x, z, lo.y, lo.y + DRIPSTONE_CELL)) {
                    const glm::vec3 ceiling = {x, gap.ceiling, z};
                    const bool floored = !std::isnan(gap.floor);
                    const float height = floored ? gap.ceiling - gap.floor : MAX_GAP;
                    // groups: dense where the water comes through, bare rock in between
                    const float growth = calc::cave_wetness(ceiling, seed) * calc::limestone_weight(ceiling) *
                                         glm::smoothstep(-0.15f, 0.25f, calc::gradient_noise(ceiling / 8.0f, seed + 151u));
                    const float slope = -grid.normal(ceiling).y; // 1: level ceiling
                    if (next() >= growth || height < MIN_GAP || slope < 0.5f || ground - gap.ceiling < MIN_COVER) continue;

                    const auto add = [&](const glm::vec3 p, const DripstoneKind kind, const float length, const float radius,
                                         const float sink) {
                        const float up = kind == DripstoneKind::STALACTITE ? 1.0f : -1.0f;
                        out.push_back({.position = glm::dvec3(p.x, p.y + up * sink, p.z),
                                       .kind = kind,
                                       .length = length + sink,
                                       .radius = radius,
                                       .yaw = next() * 6.2831853f,
                                       .tint = 0.85f + 0.3f * next(),
                                       .variant = static_cast<uint8_t>(h & 3u)});
                    };
                    const float a = next();
                    const float hanging = MAX_LENGTH * (1.0f - std::exp(-height * (0.05f + 0.55f * a * a) / MAX_LENGTH));
                    const float standing = hanging * (0.3f + 0.5f * next());
                    const glm::vec3 floor = {x, gap.floor, z};
                    const float floorSlope = floored ? grid.normal(floor).y : 0.0f;
                    // met in the middle, or old enough to have: some of the pairs in lower rooms
                    const bool grown = height < 12.0f && next() < 0.18f;
                    if (floorSlope > 0.5f && (grown || hanging + standing >= height * 0.85f)) {
                        const float r = 0.12f + height * (0.04f + 0.05f * next());
                        const float top = grid.rootDepth(ceiling, r, 1.0f), foot = grid.rootDepth(floor, r, -1.0f);
                        if (top >= 0.0f && foot >= 0.0f) add(floor, DripstoneKind::COLUMN, height + top, r, foot);
                    } else {
                        const float r = 0.04f + hanging * (0.04f + 0.08f * next());
                        const float sink = grid.rootDepth(ceiling, r, 1.0f);
                        if (sink < 0.0f) continue;
                        add(ceiling, DripstoneKind::STALACTITE, hanging, r, sink);
                        if (floorSlope > 0.6f && height < 30.0f) { // higher up the drops spray
                            const float rs = 0.08f + standing * (0.10f + 0.10f * next());
                            const float foot = grid.rootDepth(floor, rs, -1.0f);
                            if (foot >= 0.0f) add(floor, DripstoneKind::STALAGMITE, standing, rs, foot);
                        }
                    }
                    // thin young ones around it
                    const int companions = static_cast<int>(next() * 6.0f);
                    for (int k = 0; k < companions; ++k) {
                        const float angle = next() * 6.2831853f, reach = 0.35f + 1.3f * next();
                        const glm::vec2 xz = {x + std::cos(angle) * reach, z + std::sin(angle) * reach};
                        const float top = gap.ceiling + 1.2f, bottom = gap.ceiling - 1.2f;
                        if (grid.at({xz.x, top, xz.y}) > 0.0f && grid.at({xz.x, bottom, xz.y}) <= 0.0f) {
                            const glm::vec3 p = {xz.x, grid.surface(xz.x, xz.y, top, bottom), xz.y};
                            const float length = std::min(0.15f + 0.9f * next() * next(), height * 0.4f);
                            const float r = 0.02f + 0.05f * length;
                            const float depth = grid.rootDepth(p, r, 1.0f);
                            if (depth >= 0.0f) add(p, DripstoneKind::STALACTITE, length, r, depth);
                        }
                    }
                }
            }
        }
        return out;
    }
} // namespace merutilm::biome
