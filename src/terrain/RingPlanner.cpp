//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "RingPlanner.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <ranges>
#include "Density.hpp"

namespace merutilm::biome {

    namespace {
        uint64_t columnKey(const int32_t level, const int32_t cx, const int32_t cz) {
            return (static_cast<uint64_t>(level) << 56) ^ (static_cast<uint64_t>(static_cast<uint32_t>(cx)) << 28) ^
                   static_cast<uint64_t>(static_cast<uint32_t>(cz));
        }
    } // namespace

    std::optional<RingPlan> RingPlanner::plan(const glm::dvec3 &camera, const uint32_t newSeed, const int32_t levels,
                                              const int32_t fastestLevel) {
        if (seed != newSeed || columnRanges.size() > MAX_COLUMNS) {
            columnRanges.clear();
            columnsAhead.clear();
        }
        seed = newSeed;
        const int32_t finest = fastestLevel > 0 ? fastestLevel : inCaves(camera) ? Constants::CAVE_LEVEL : 0;
        const glm::ivec3 cameraChunk = {floorDiv(camera.x, Constants::CHUNK_SIZE0), floorDiv(camera.y, Constants::CHUNK_SIZE0),
                                        floorDiv(camera.z, Constants::CHUNK_SIZE0)};
        if (last.seed == seed && last.levels == levels && last.cameraChunk == cameraChunk && last.finestLevel == finest) {
            prepareColumns();
            return std::nullopt;
        }
        last = {.seed = seed, .levels = levels, .cameraChunk = cameraChunk, .finestLevel = finest};
        RingPlan result = chunksAround(camera);
        planColumns(camera);
        return result;
    }

    bool RingPlanner::inCaves(const glm::dvec3 &camera) {
        const double margin = last.finestLevel == Constants::CAVE_LEVEL ? 10.0 : 25.0;
        const int32_t cx = floorDiv(camera.x, chunkSize(1)), cz = floorDiv(camera.z, chunkSize(1));

        // 3 x 3 columns of level 1 cover the ring of CAVE_LEVEL
        for (int32_t k = 0; k < 9; ++k) {
            if (camera.y > columnRange(1, cx + k % 3 - 1, cz + k / 3 - 1).lowest - margin) return false;
        }
        return true;
    }

    RingPlan RingPlanner::chunksAround(const glm::dvec3 &camera) {
        std::vector<std::pair<double, ChunkKey>> pending;
        const int32_t finest = last.finestLevel;
        for (int32_t level = finest; level < last.levels; ++level) {
            const double size = chunkSize(level);
            // ring centre snapped to the next coarser grid; hole = level - 1 ring, in this level's units
            const glm::ivec3 unit = {floorDiv(camera.x, size), floorDiv(camera.y, size), floorDiv(camera.z, size)};
            const glm::ivec3 centre = {floorDiv(camera.x, size * 2) * 2, floorDiv(camera.y, size * 2) * 2,
                                       floorDiv(camera.z, size * 2) * 2};
            // Caves run from the surface to the mantle, so a level that meshes caves keeps every chunk of its ring below
            // the surface band. Only LOD 0 (and the level-1 chunks around its region, which carry its caves on their
            // boundary samples) do: further out the caves are hidden by rock anyway, and the coarser levels close
            // every tunnel at the LOD boundary (no caves on their side), so no opening into the void appears.
            const bool cavesHere = calc::cave_weight_for_voxel(voxelSize(level)) > 0.0f;
            const bool cavesInHole = level > finest && calc::cave_weight_for_voxel(voxelSize(level - 1)) > 0.0f;
            for (int32_t z = centre.z - Constants::RING_HALF; z < centre.z + Constants::RING_HALF; ++z) {
                for (int32_t x = centre.x - Constants::RING_HALF; x < centre.x + Constants::RING_HALF; ++x) {
                    // a column of LOD 0 holds those of CAVE_LEVEL
                    const ColumnRange range = level < 0 ? columnRange(0, x >> -level, z >> -level) : columnRange(level, x, z);
                    for (int32_t y = centre.y - Constants::RING_HALF; y < centre.y + Constants::RING_HALF; ++y) {
                        const bool inHole = level > finest && x >= unit.x - 2 && x < unit.x + 2 && y >= unit.y - 2 &&
                                            y < unit.y + 2 && z >= unit.z - 2 && z < unit.z + 2;
                        if (inHole) {
                            continue;
                        }
                        uint32_t relation = ChunkKey::NO_HOLE;
                        if (level > finest) {
                            const glm::ivec3 rel = glm::ivec3(x, y, z) - (unit - 2);
                            if (glm::all(glm::greaterThanEqual(rel, glm::ivec3(-1))) &&
                                glm::all(glm::lessThanEqual(rel, glm::ivec3(Constants::HOLE_CHUNKS)))) {
                                relation = static_cast<uint32_t>(rel.x + 1) | static_cast<uint32_t>(rel.y + 1) << 3 |
                                           static_cast<uint32_t>(rel.z + 1) << 6;
                            }
                        }
                        const bool caves = cavesHere || (cavesInHole && relation != ChunkKey::NO_HOLE);
                        const double y0 = y * size;
                        const double y1 = y0 + size;
                        const double surfaceTop = range.highest + Constants::SURFACE_NOISE_MARGIN;
                        const bool surface = y1 >= std::min(range.lowest, range.pitBottom) - Constants::SURFACE_NOISE_MARGIN && y0 <= surfaceTop;
                        const bool underground = caves && y0 <= surfaceTop && y1 >= Constants::MANTLE_FLOOR;
                        const bool mantle = y1 >= Constants::MANTLE_BAND_MIN && y0 <= Constants::MANTLE_BAND_MAX;
                        if (!surface && !underground && !mantle) {
                            continue;
                        }
                        const ChunkKey key = {{x, y, z}, level, relation};
                        const glm::dvec3 centreWorld = (glm::dvec3(x, y, z) + 0.5) * size;
                        pending.emplace_back(level * 1e7 + glm::distance(centreWorld, camera), key);
                    }
                }
            }
        }
        // highest priority (low level, near) at the back: pop_back is O(1)
        std::ranges::sort(pending, [](const auto &a, const auto &b) { return a.first > b.first; });
        RingPlan plan = last;
        plan.chunks.reserve(pending.size());
        for (const auto &key: pending | std::views::values) {
            plan.chunks.push_back(key);
        }
        const double size = chunkSize(last.levels - 1);
        const glm::dvec3 centre = glm::floor(camera / (size * 2)) * size * 2.0;
        plan.lowest = centre - Constants::RING_HALF * size;
        plan.highest = centre + Constants::RING_HALF * size;
        return plan;
    }

    void RingPlanner::planColumns(const glm::dvec3 &camera) {
        // the ring centres move by two chunks at a time
        constexpr int32_t REACH = Constants::RING_HALF + 2;
        columnsAhead.clear();
        for (int32_t level = last.levels - 1; level >= 0; --level) {
            const double size = chunkSize(level);
            const int32_t cx = floorDiv(camera.x, size * 2) * 2, cz = floorDiv(camera.z, size * 2) * 2;
            for (int32_t z = cz - REACH; z < cz + REACH; ++z) {
                for (int32_t x = cx - REACH; x < cx + REACH; ++x) {
                    if (!columnRanges.contains(columnKey(level, x, z))) columnsAhead.emplace_back(x, z, level);
                }
            }
        }
    }

    void RingPlanner::prepareColumns() {
        const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double, std::milli>(COLUMNS_MS);
        while (!columnsAhead.empty() && std::chrono::steady_clock::now() < end) {
            const glm::ivec3 column = columnsAhead.back();
            columnsAhead.pop_back();

            // only for the entry it leaves in columnRanges
            static_cast<void>(columnRange(column.z, column.x, column.y));
        }
    }

    RingPlanner::ColumnRange RingPlanner::columnRange(const int32_t level, const int32_t cx, const int32_t cz) {
        const uint64_t key = columnKey(level, cx, cz);
        if (const auto it = columnRanges.find(key); it != columnRanges.end()) {
            return it->second;
        }
        constexpr uint32_t N = 8;
        const double size = chunkSize(level);
        const float spacing = static_cast<float>(size / N);
        float lo = 1e9f, hi = -1e9f, mouthBottom = 1e9f;
        for (uint32_t z = 0; z <= N; ++z) {
            for (uint32_t x = 0; x <= N; ++x) {
                float mountain;
                calc::InlandWater water;
                calc::Cliff cliff;
                calc::ZoneGround ground;
                const float h = calc::base_height_water({static_cast<float>(cx * size + x * spacing),
                                                         static_cast<float>(cz * size + z * spacing)},
                                                        seed, &mountain, water, cliff, ground);
                lo = std::min(lo, h);
                hi = std::max(hi, h);

                // towers and walls of the zones may stand between the samples
                const float jump = ground.fade * calc::largest_step(ground.biome, spacing);
                lo = std::min(lo, h - jump);
                hi = std::max(hi, h + jump);

                // so may the channel of a stream
                const glm::vec2 xz = {static_cast<float>(cx * size + x * spacing), static_cast<float>(cz * size + z * spacing)};
                lo = std::min(lo, calc::lowest_bed(xz, spacing * 0.75f, seed));
                if (cliff.rise <= 0.0f) continue;

                // the wall may stand between the samples; the corners of a rock wall change the distance faster
                if (std::abs(cliff.line.distance) < spacing * (cliff.wall > 0.0f ? 3.0f : 1.5f) + calc::CLIFF_REACH) {
                    lo = std::min(lo, cliff.low);
                    hi = std::max(hi, cliff.low + cliff.rise);
                }
                const bool entrance = !cliff.fall && cliff.wall <= 0.0f && cliff.line.distance > -spacing && cliff.line.distance < calc::MOUTH_LENGTH + 40.0f + spacing;
                if (entrance) mouthBottom = std::min(mouthBottom, cliff.low - calc::MOUTH_DROP - 10.0f);
            }
        }
        // ridges between samples can rise above the sampled maximum
        ColumnRange range = {.lowest = lo - spacing * 0.25f, .highest = hi + spacing * 0.25f + 8.0f};

        // the levels with pits, and the next one: it closes them around the region of its finer level
        if (calc::pits_for_voxel(voxelSize(level) * 0.5f)) {
            range.pitBottom = std::min(range.pitBottom, mouthBottom);
            const auto cell = [](const double x) { return floorDiv(x, calc::KARST_CELL); };
            for (int32_t z = cell(cz * size); z <= cell((cz + 1) * size); ++z) {
                for (int32_t x = cell(cx * size); x <= cell((cx + 1) * size); ++x) {
                    calc::Doline dl;
                    if (!calc::doline_at((glm::vec2(x, z) + 0.5f) * calc::KARST_CELL, seed, dl) || dl.pitDepth <= 0.0f) continue;
                    float mountain;
                    const float h = calc::base_height(dl.centre, seed, &mountain);
                    if (calc::karst_mask(dl.centre, h + dl.depth, seed) > 0.0f) range.pitBottom = std::min(range.pitBottom, h - dl.pitDepth);
                }
            }
        }
        columnRanges.emplace(key, range);
        return range;
    }
} // namespace merutilm::biome
