//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#include "ChunkStreamer.hpp"
#include "TransvoxelTables.hpp"

#include <algorithm>
#include <chrono>
#include <ranges>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vulkan-helper/engine/executor/ScopedNewCommandBufferExecutor.hpp>
#include <vulkan-helper/engine/executor/ScopedPipelineBarrierRecorder.hpp>
#include <vulkan-helper/util/BufferImageContextUtils.hpp>
#include <vulkan-helper/util/Constants.hpp>
#include "Density.hpp"

namespace merutilm::biome {

    // ---------------- pool allocator ----------------

    std::optional<uint32_t> PoolAllocator::allocate(const uint32_t size) {
        for (auto it = freeRanges.begin(); it != freeRanges.end(); ++it) {
            if (it->second < size) {
                continue;
            }
            const uint32_t offset = it->first;
            const uint32_t rest = it->second - size;
            freeRanges.erase(it);
            if (rest > 0) {
                freeRanges.emplace(offset + size, rest);
            }
            used += size;
            return offset;
        }
        return std::nullopt;
    }

    void PoolAllocator::free(uint32_t offset, uint32_t size) {
        used -= size;
        auto next = freeRanges.lower_bound(offset);
        if (next != freeRanges.end() && offset + size == next->first) {
            size += next->second;
            next = freeRanges.erase(next);
        }
        if (next != freeRanges.begin()) {
            if (auto prev = std::prev(next); prev->first + prev->second == offset) {
                prev->second += size;
                return;
            }
        }
        freeRanges.emplace(offset, size);
    }

    // ---------------- streamer ----------------

    namespace {
        constexpr uint32_t DENSITY_GROUPS = (Constants::CHUNK_SAMPLES + Constants::LOCAL_SIZE - 1) / Constants::LOCAL_SIZE;
        constexpr uint32_t EXTRACT_GROUPS = Constants::CHUNK_CELLS / Constants::LOCAL_SIZE;
        constexpr uint32_t GROUP_INVOCATIONS = Constants::LOCAL_SIZE * Constants::LOCAL_SIZE * Constants::LOCAL_SIZE;
        // chunk_density.comp: 4 x 16 x 4 samples per group
        constexpr uint32_t COLUMN_SAMPLES = 16, DENSITY_GROUP_SAMPLES = 256;
        constexpr VkExtent3D LATTICE_GROUPS = {DENSITY_GROUPS, (Constants::CHUNK_SAMPLES + COLUMN_SAMPLES - 1) / COLUMN_SAMPLES,
                                               DENSITY_GROUPS};
        constexpr uint32_t FACE_DENSITY_GROUPS =
                (Constants::FACE_SAMPLES * Constants::FACE_SAMPLES + DENSITY_GROUP_SAMPLES - 1) / DENSITY_GROUP_SAMPLES;
        constexpr uint32_t TRANSITION_GROUPS = Constants::CHUNK_CELLS * Constants::CHUNK_CELLS / GROUP_INVOCATIONS;

        // debug switch for before/after comparisons: BIOME_SIM_NO_TRANSITIONS=1 disables transition cells
        const bool TRANSITIONS_ENABLED = std::getenv("BIOME_SIM_NO_TRANSITIONS") == nullptr;

        int holeRelationAxis(const uint32_t relation, const int axis) {
            return static_cast<int>((relation >> (3 * axis)) & 7u) - 1;
        }

        int floorDiv(const double v, const double unit) { return static_cast<int>(std::floor(v / unit)); }

        uint64_t columnKey(const int level, const int cx, const int cz) {
            return (static_cast<uint64_t>(level) << 56) ^ (static_cast<uint64_t>(static_cast<uint32_t>(cx)) << 28) ^
                   static_cast<uint64_t>(static_cast<uint32_t>(cz));
        }
    } // namespace

    uint32_t ChunkStreamer::poolTriangleCapacity(vkh::Core &core) {
        const uint64_t maxRange = core.getPhysicalDeviceLoader().getPhysicalDeviceProperties().limits.maxStorageBufferRange;
        return static_cast<uint32_t>(std::min<uint64_t>(Constants::POOL_TRIANGLES, maxRange / (3 * sizeof(uint16_t))));
    }

    uint32_t ChunkStreamer::poolVertexCapacity(vkh::Core &core) {
        const uint64_t maxRange = core.getPhysicalDeviceLoader().getPhysicalDeviceProperties().limits.maxStorageBufferRange;
        return static_cast<uint32_t>(std::min<uint64_t>(Constants::POOL_VERTICES, maxRange / sizeof(PackedVertex)));
    }

    ChunkStreamer::ChunkStreamer(vkh::Engine &engine, vkh::WindowContext &wc, const vkh::BufferContext &waterNet) :
        engine(engine), wc(wc), waterNet(waterNet), pool(poolTriangleCapacity(engine.getCore())),
        vertexPool(poolVertexCapacity(engine.getCore())) {
        vkh::Core &core = engine.getCore();
        constexpr VkMemoryPropertyFlags HOST = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        scratchBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(float) * chunkScratchCount() * Constants::BATCH_CHUNKS,
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                       .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});
        vertexBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(PackedVertex) * static_cast<VkDeviceSize>(vertexPool.getCapacity()),
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | vkh::AccelerationStructureUtils::GEOMETRY_INPUT_USAGE,
                       .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});
        indexBuffer = vkh::BufferContext::createContext(
                core, {.size = 3ull * sizeof(uint16_t) * pool.getCapacity(),
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                                vkh::AccelerationStructureUtils::GEOMETRY_INPUT_USAGE,
                       .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});
        edgeBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(uint32_t) * static_cast<VkDeviceSize>(chunkEdgeCount()) * Constants::BATCH_CHUNKS,
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                       .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});
        countBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(uint32_t) * 2 * Constants::BATCH_CHUNKS,
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                                VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                       .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});
        tableBuffer = vkh::BufferContext::createContext(core, {.size = sizeof(ChunkEntry) * Constants::MAX_CHUNK_SLOTS,
                                                               .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                                               .properties = HOST});
        drawBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(VkDrawIndexedIndirectCommand) * Constants::MAX_CHUNK_SLOTS *
                               vkh::Constants::MAX_FRAMES_IN_FLIGHT,
                       .usage = VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                       .properties = HOST});
        cellTableBuffer = vkh::BufferContext::createContext(core, {.size = sizeof(TransvoxelTables),
                                                                   .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                                                   .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});
        {
            const vkh::ScopedNewCommandBufferExecutor executor(core, wc.getCommandPool());

            // the largest size this command takes is 64 KiB
            vkCmdUpdateBuffer(executor.getCommandBuffer().getCommandBufferHandle(), cellTableBuffer.buffer, 0,
                              sizeof(TransvoxelTables), &TRANSVOXEL_TABLES);
        }
        vkh::BufferContext::mapMemory(core, tableBuffer);
        vkh::BufferContext::mapMemory(core, drawBuffer);

        accel = std::make_unique<TerrainAccel>(engine, wc);
        densityPass = vkh::ComputePipelineConfigurator::createComputePipeline<CPCChunkDensity>(computeConfigurators,
                                                                                               engine, wc);
        extractPass = vkh::ComputePipelineConfigurator::createComputePipeline<CPCChunkExtract>(computeConfigurators,
                                                                                               engine, wc);
        densityPass->bindBuffers({&scratchBuffer, &waterNet});
        extractPass->bindBuffers({&scratchBuffer, &vertexBuffer, &countBuffer, &indexBuffer, &edgeBuffer, &cellTableBuffer});

        freeSlots.reserve(Constants::MAX_CHUNK_SLOTS);
        for (uint32_t i = Constants::MAX_CHUNK_SLOTS; i-- > 0;) {
            freeSlots.push_back(i);
        }
    }

    ChunkStreamer::~ChunkStreamer() {
        vkh::Core &core = engine.getCore();
        core.getLogicalDevice().waitDeviceIdle();
        for (Chunk &chunk: resident | std::views::values) {
            accel->destroyBlas(chunk.blas);
        }
        accel.reset();
        computeConfigurators.clear();
        for (auto *buffer: {&scratchBuffer, &vertexBuffer, &indexBuffer, &edgeBuffer, &countBuffer, &cellTableBuffer,
                             &tableBuffer, &drawBuffer}) {
            vkh::BufferContext::destroyContext(core, *buffer);
        }
    }

    uint32_t ChunkStreamer::transitionCode(const uint32_t holeRelation) {
        if (holeRelation == ChunkKey::NO_HOLE || !TRANSITIONS_ENABLED) {
            return Constants::NO_TRANSITION;
        }
        int faceAxis = -1;
        for (int axis = 0; axis < 3; ++axis) {
            const int r = holeRelationAxis(holeRelation, axis);
            if (r < 0 || r >= Constants::HOLE_CHUNKS) {
                if (faceAxis >= 0) {
                    return Constants::NO_TRANSITION; // touches the hole along an edge or a corner only
                }
                faceAxis = axis;
            }
        }
        if (faceAxis < 0) {
            return Constants::NO_TRANSITION; // inside the hole (never generated)
        }
        // below the hole on this axis -> the transition is on the chunk's max face
        const uint32_t face = 2u * faceAxis + (holeRelationAxis(holeRelation, faceAxis) < 0 ? 1u : 0u);
        uint32_t taper = 0;
        for (int axis = 0; axis < 3; ++axis) {
            if (axis == faceAxis) {
                continue;
            }
            // the side neighbour shares this transition plane only while it still faces the hole
            const int r = holeRelationAxis(holeRelation, axis);
            if (r == 0) taper |= 1u << (2 * axis);
            if (r == Constants::HOLE_CHUNKS - 1) taper |= 1u << (2 * axis + 1);
        }
        return face | taper << 8;
    }

    int ChunkStreamer::levelsForViewDistance(const double viewDistance) {
        // outermost half extent = RING_HALF * CHUNK_SIZE0 * 2^(levels - 1) >= view distance
        const double firstHalf = Constants::RING_HALF * Constants::CHUNK_SIZE0;
        const int needed = static_cast<int>(std::ceil(std::log2(std::max(1.0, viewDistance / firstHalf)))) + 1;
        return std::clamp(needed, 1, Constants::MAX_LEVELS);
    }

    void ChunkStreamer::reset(const uint32_t newSeed) {
        engine.getCore().getLogicalDevice().waitDeviceIdle();
        for (Chunk &chunk: resident | std::views::values) {
            accel->destroyBlas(chunk.blas);
        }
        resident.clear();
        desired.clear();
        queue.clear();
        deferred.clear();
        columnRanges.clear();
        columnsAhead.clear();
        pool.clear();
        vertexPool.clear();
        freeSlots.clear();
        for (uint32_t i = Constants::MAX_CHUNK_SLOTS; i-- > 0;) {
            freeSlots.push_back(i);
        }
        seed = newSeed;
        dirty = true;
        validatedBatches = 0;
        stats = {};
    }

    void ChunkStreamer::setLevels(const int newLevels) {
        if (newLevels != levels) {
            levels = newLevels;
            dirty = true;
        }
    }

    ChunkStreamer::ColumnRange ChunkStreamer::columnRange(const int level, const int cx, const int cz) {
        const uint64_t key = columnKey(level, cx, cz);
        if (const auto it = columnRanges.find(key); it != columnRanges.end()) {
            return it->second;
        }
        constexpr int N = 8;
        const double size = chunkSize(level);
        const float spacing = static_cast<float>(size / N);
        float lo = 1e9f, hi = -1e9f, mouthBottom = 1e9f;
        for (int z = 0; z <= N; ++z) {
            for (int x = 0; x <= N; ++x) {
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
            for (int z = cell(cz * size); z <= cell((cz + 1) * size); ++z) {
                for (int x = cell(cx * size); x <= cell((cx + 1) * size); ++x) {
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

    bool ChunkStreamer::inCaves(const glm::dvec3 &camera) {
        const double margin = fineCaves ? 10.0 : 25.0;
        const int cx = floorDiv(camera.x, chunkSize(1)), cz = floorDiv(camera.z, chunkSize(1));

        // 3 x 3 columns of level 1 cover the ring of CAVE_LEVEL
        for (int k = 0; k < 9; ++k) {
            if (camera.y > columnRange(1, cx + k % 3 - 1, cz + k / 3 - 1).lowest - margin) return false;
        }
        return true;
    }

    void ChunkStreamer::planColumns(const glm::dvec3 &camera) {
        // the ring centres move by two chunks at a time
        constexpr int REACH = Constants::RING_HALF + 2;
        columnsAhead.clear();
        for (int level = levels - 1; level >= 0; --level) {
            const double size = chunkSize(level);
            const int cx = floorDiv(camera.x, size * 2) * 2, cz = floorDiv(camera.z, size * 2) * 2;
            for (int z = cz - REACH; z < cz + REACH; ++z) {
                for (int x = cx - REACH; x < cx + REACH; ++x) {
                    if (!columnRanges.contains(columnKey(level, x, z))) columnsAhead.emplace_back(x, z, level);
                }
            }
        }
    }

    void ChunkStreamer::prepareColumns() {
        const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double, std::milli>(COLUMNS_MS);
        while (!columnsAhead.empty() && std::chrono::steady_clock::now() < end) {
            const glm::ivec3 column = columnsAhead.back();
            columnsAhead.pop_back();

            // only for the entry it leaves in columnRanges
            static_cast<void>(columnRange(column.z, column.x, column.y));
        }
    }

    void ChunkStreamer::rebuildDesired(const glm::dvec3 &camera) {
        desired.clear();
        std::vector<std::pair<double, ChunkKey>> pending;
        const int finest = finestLevel();
        for (int level = finest; level < levels; ++level) {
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
            for (int z = centre.z - Constants::RING_HALF; z < centre.z + Constants::RING_HALF; ++z) {
                for (int x = centre.x - Constants::RING_HALF; x < centre.x + Constants::RING_HALF; ++x) {
                    // a column of LOD 0 holds those of CAVE_LEVEL
                    const ColumnRange range = level < 0 ? columnRange(0, x >> -level, z >> -level) : columnRange(level, x, z);
                    for (int y = centre.y - Constants::RING_HALF; y < centre.y + Constants::RING_HALF; ++y) {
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
                        desired.insert(key);
                        if (!resident.contains(key)) {
                            const glm::dvec3 centreWorld = (glm::dvec3(x, y, z) + 0.5) * size;
                            pending.emplace_back(level * 1e7 + glm::distance(centreWorld, camera), key);
                        }
                    }
                }
            }
        }
        // highest priority (low level, near) at the back: pop_back is O(1)
        std::ranges::sort(pending, [](const auto &a, const auto &b) { return a.first > b.first; });
        queue.clear();
        deferred.clear(); // not resident: pending again if still desired
        queue.reserve(pending.size());
        for (const auto &key: pending | std::views::values) {
            queue.push_back(key);
        }
    }

    void ChunkStreamer::update(const glm::dvec3 &camera, const double batchBudgetMs) {
        const glm::ivec3 cameraChunk = {floorDiv(camera.x, Constants::CHUNK_SIZE0),
                                        floorDiv(camera.y, Constants::CHUNK_SIZE0),
                                        floorDiv(camera.z, Constants::CHUNK_SIZE0)};
        const bool fine = inCaves(camera);
        if (dirty || cameraChunk != lastCameraChunk || fine != fineCaves) {
            fineCaves = fine;
            rebuildDesired(camera);
            planColumns(camera);
            lastCameraChunk = cameraChunk;
            dirty = false;
        } else {
            prepareColumns();
        }
        if (!queue.empty()) {
            processBatch(batchBudgetMs);
        } else {
            // only once everything desired is ready: avoids holes while rings move
            const bool freed = releaseUndesired();
            if (freed && !deferred.empty()) {
                queue.swap(deferred); // one more try with the freed space, nearest first again
                std::ranges::reverse(queue);
            }
        }
        stats.levels = static_cast<uint32_t>(levels);
        stats.queued = static_cast<uint32_t>(queue.size());
        stats.resident = static_cast<uint32_t>(resident.size());
        stats.poolUsed = pool.getUsed();
        stats.poolCapacity = pool.getCapacity();
        stats.vertexPoolUsed = vertexPool.getUsed();
        stats.blasBytes = accel->getBlasBytes();
        stats.tlasBytes = accel->getTlasBytes();
        stats.vertexPoolCapacity = vertexPool.getCapacity();
    }

    bool ChunkStreamer::releaseUndesired() {
        bool waited = false;
        for (auto it = resident.begin(); it != resident.end();) {
            if (desired.contains(it->first)) {
                ++it;
                continue;
            }
            if (!waited) {
                engine.getCore().getLogicalDevice().waitDeviceIdle(); // in-flight frames may still draw it
                waited = true;
            }
            if (it->second.slot != UINT32_MAX) {
                accel->destroyBlas(it->second.blas);
                pool.free(it->second.poolOffset, it->second.triangles);
                vertexPool.free(it->second.vertexOffset, it->second.vertices);
                stats.vertices -= it->second.vertices;
                freeSlots.push_back(it->second.slot);
                stats.triangles -= it->second.triangles;
                stats.trianglesPerLevel[std::max(it->first.level, 0)] -= it->second.triangles;
                --stats.meshedPerLevel[std::max(it->first.level, 0)];
                --stats.meshed;
            }
            if (transitionCode(it->first.holeRelation) != Constants::NO_TRANSITION) {
                --stats.transitionChunks;
            }
            it = resident.erase(it);
        }
        return waited;
    }

    void ChunkStreamer::processBatch(const double budgetMs) {
        vkh::Core &core = engine.getCore();
        std::vector<ChunkKey> batch;
        while (!queue.empty() && batch.size() < static_cast<size_t>(batchSize)) {
            const ChunkKey key = queue.back();
            queue.pop_back();
            if (desired.contains(key) && !resident.contains(key)) {
                batch.push_back(key);
            }
        }
        if (batch.empty()) {
            return;
        }
        const auto begin = std::chrono::steady_clock::now();
        const uint32_t scratchPerChunk = chunkScratchCount();
        auto paramsFor = [&](const uint32_t b, const uint32_t mode, const uint32_t base, const uint32_t capacity) {
            const ChunkKey &key = batch[b];
            const double size = chunkSize(key.level);
            const glm::dvec3 origin = glm::dvec3(key.coord) * size;
            glm::vec4 hole(0.0f);
            if (key.holeRelation != ChunkKey::NO_HOLE) {
                const glm::ivec3 holeMin = key.coord - glm::ivec3(holeRelationAxis(key.holeRelation, 0),
                                                                  holeRelationAxis(key.holeRelation, 1),
                                                                  holeRelationAxis(key.holeRelation, 2));
                hole = glm::vec4(glm::vec3(glm::dvec3(holeMin) * size), voxelSize(key.level - 1));
            }
            return ChunkPassParams{.origin = glm::vec4(glm::vec3(origin), voxelSize(key.level)),
                                   .a = {seed, b * scratchPerChunk, b, mode},
                                   .b = {base, capacity, transitionCode(key.holeRelation), 0},
                                   .hole = hole};
        };
        auto hasTransition = [&](const uint32_t b) {
            return transitionCode(batch[b].holeRelation) != Constants::NO_TRANSITION;
        };
        // regular cells, then the transition cells of the chunk's transition face (same counter)
        auto extractParams = [&](const uint32_t b, const uint32_t mode, const Chunk &chunk) {
            ChunkPassParams params = paramsFor(b, mode, chunk.poolOffset, chunk.triangles);
            params.c = {chunk.vertexOffset, chunk.vertices, 0, 0};
            return params;
        };
        // shared edge vertices of the batch (they must be complete before any regular cell indexes them)
        auto recordEdges = [&](const VkCommandBuffer cbh, const uint32_t b, const uint32_t writeBit, const Chunk &chunk) {
            extractPass->setGroupCount({DENSITY_GROUPS, DENSITY_GROUPS, DENSITY_GROUPS}); // 33^3 lattice points
            extractPass->setParams(extractParams(b, writeBit | ExtractMode::EDGES, chunk));
            extractPass->cmdRender(cbh, 0, {});
        };
        // regular cells, then the transition cells of the chunk's transition face (same counters)
        auto recordCells = [&](const VkCommandBuffer cbh, const uint32_t b, const uint32_t writeBit, const Chunk &chunk) {
            extractPass->setGroupCount({EXTRACT_GROUPS, EXTRACT_GROUPS, EXTRACT_GROUPS});
            extractPass->setParams(extractParams(b, writeBit, chunk));
            extractPass->cmdRender(cbh, 0, {});
            if (hasTransition(b)) {
                extractPass->setGroupCount({TRANSITION_GROUPS, 1, 1});
                extractPass->setParams(extractParams(b, writeBit | ExtractMode::TRANSITION, chunk));
                extractPass->cmdRender(cbh, 0, {});
            }
        };

        // pass 1: density + triangle count
        {
            const vkh::ScopedNewCommandBufferExecutor executor(core, wc.getCommandPool());
            const VkCommandBuffer cbh = executor.getCommandBuffer().getCommandBufferHandle();
            vkh::BufferImageContextUtils::cmdClearBuffer(cbh, countBuffer, 0, VK_WHOLE_SIZE, 0);
            for (uint32_t b = 0; b < batch.size(); ++b) {
                densityPass->setGroupCount(LATTICE_GROUPS);
                densityPass->setParams(paramsFor(b, static_cast<uint32_t>(DensityMode::LATTICE), 0, 0));
                densityPass->cmdRender(cbh, 0, {});
                if (hasTransition(b)) {
                    densityPass->setGroupCount({FACE_DENSITY_GROUPS, 1, 1});
                    densityPass->setParams(paramsFor(b, static_cast<uint32_t>(DensityMode::TRANSITION_FACE), 0, 0));
                    densityPass->cmdRender(cbh, 0, {});
                }
            }
            {
                vkh::ScopedPipelineBarrierRecorder barrier(cbh);
                barrier.cmdMemoryBarrier(VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                                         VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
                                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
            }
            for (uint32_t b = 0; b < batch.size(); ++b) {
                recordEdges(cbh, b, 0, Chunk{});
                recordCells(cbh, b, 0, Chunk{});
            }
        }
        const std::vector<uint32_t> counts =
                vkh::BufferImageContextUtils::readbackBuffer<uint32_t>(core, wc.getCommandPool(), countBuffer);

        if (validatedBatches < ChunkValidation::VALIDATED_BATCHES) {
            validateSlot0(paramsFor(0, 0, 0, 0));
            ++validatedBatches;
        }
        // CPU check of the first transition faces (positions, hole cave weight)
        for (uint32_t b = 0; b < batch.size() && stats.faceValidation.samples < 4ull * faceSampleCount(); ++b) {
            if (hasTransition(b)) {
                validateFace(b, paramsFor(b, 0, 0, 0));
            }
        }

        // CPU allocation
        std::vector<Chunk> chunks(batch.size());
        std::vector<bool> placed(batch.size(), true); // false: no space, stays out of the resident set
        for (uint32_t b = 0; b < batch.size(); ++b) {
            const uint32_t vertices = counts[2 * b];
            const uint32_t triangles = counts[2 * b + 1];
            if (triangles == 0) {
                continue;
            }
            if (vertices > Constants::MAX_CHUNK_VERTICES) {
                std::printf("[streamer] chunk with %u vertices exceeds uint16 indices, skipped\n", vertices);
                continue;
            }
            const auto offset = pool.allocate(triangles);
            const auto vertexOffset = vertexPool.allocate(vertices);
            if (!offset || !vertexOffset || freeSlots.empty()) {
                if (offset) pool.free(*offset, triangles);
                if (vertexOffset) vertexPool.free(*vertexOffset, vertices);
                std::printf("[streamer] pool or slot table full, chunk deferred\n");
                placed[b] = false;
                deferred.push_back(batch[b]);
                continue;
            }
            chunks[b] = {.slot = freeSlots.back(), .poolOffset = *offset, .triangles = triangles,
                         .vertexOffset = *vertexOffset, .vertices = vertices};
            freeSlots.pop_back();
        }

        // pass 2: write triangles into the allocated ranges
        {
            const vkh::ScopedNewCommandBufferExecutor executor(core, wc.getCommandPool());
            const VkCommandBuffer cbh = executor.getCommandBuffer().getCommandBufferHandle();
            {
                vkh::ScopedPipelineBarrierRecorder barrier(cbh);
                barrier.cmdMemoryBarrier(VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                                         VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
            }
            vkh::BufferImageContextUtils::cmdClearBuffer(cbh, countBuffer, 0, VK_WHOLE_SIZE, 0);
            {
                vkh::ScopedPipelineBarrierRecorder barrier(cbh);
                barrier.cmdMemoryBarrier(VK_ACCESS_TRANSFER_WRITE_BIT,
                                         VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
                                         VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
            }
            for (uint32_t b = 0; b < batch.size(); ++b) {
                if (chunks[b].slot != UINT32_MAX) {
                    recordEdges(cbh, b, ExtractMode::WRITE, chunks[b]);
                }
            }
            {
                vkh::ScopedPipelineBarrierRecorder barrier(cbh); // edge table + vertex counters -> cell passes
                barrier.cmdMemoryBarrier(VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
                                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
            }
            for (uint32_t b = 0; b < batch.size(); ++b) {
                if (chunks[b].slot != UINT32_MAX) {
                    recordCells(cbh, b, ExtractMode::WRITE, chunks[b]);
                }
            }
            {
                vkh::ScopedPipelineBarrierRecorder barrier(cbh);
                barrier.cmdMemoryBarrier(VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_INDEX_READ_BIT,
                                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                         VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_VERTEX_INPUT_BIT);
            }
        }

        // BLAS of the new meshes (compacted)
        {
            std::vector<TerrainAccel::BlasInput> inputs;
            std::vector<uint32_t> owners;
            for (uint32_t b = 0; b < batch.size(); ++b) {
                if (chunks[b].slot != UINT32_MAX) {
                    inputs.push_back({chunks[b].vertexOffset, chunks[b].vertices, chunks[b].poolOffset, chunks[b].triangles});
                    owners.push_back(b);
                }
            }
            std::vector<vkh::AccelerationStructureContext> blas = accel->buildBlas(inputs, vertexBuffer, indexBuffer);
            for (size_t i = 0; i < owners.size(); ++i) {
                chunks[owners[i]].blas = blas[i];
            }
        }

        auto *table = reinterpret_cast<ChunkEntry *>(tableBuffer.mappedMemory);
        for (uint32_t b = 0; b < batch.size(); ++b) {
            if (chunks[b].slot != UINT32_MAX) {
                table[chunks[b].slot] = {glm::ivec4(batch[b].coord, batch[b].level),
                                         glm::uvec4(chunks[b].vertexOffset, chunks[b].poolOffset, chunks[b].triangles, 0)};
                stats.triangles += chunks[b].triangles;
                stats.vertices += chunks[b].vertices;
                stats.trianglesPerLevel[std::max(batch[b].level, 0)] += chunks[b].triangles;
                ++stats.meshedPerLevel[std::max(batch[b].level, 0)];
                ++stats.meshed;
            }
            if (placed[b]) {
                if (hasTransition(b)) {
                    ++stats.transitionChunks;
                }
                resident.emplace(batch[b], chunks[b]);
            }
        }
        stats.lastBatchMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
        stats.lastBatchChunks = static_cast<uint32_t>(batch.size());

        // at most twice as many at once: the next chunks may be the expensive ones of the caves
        const double fitting = static_cast<double>(batch.size()) * std::min(budgetMs / stats.lastBatchMs, 2.0);
        batchSize = std::clamp(fitting, 2.0, static_cast<double>(Constants::BATCH_CHUNKS));
    }

    void ChunkStreamer::validateSlot0(const ChunkPassParams &params) {
        vkh::Core &core = engine.getCore();
        const uint32_t samples = chunkSampleCount();
        const glm::vec3 origin = glm::vec3(params.origin);
        const float voxel = params.origin.w;
        const std::vector<float> gpu = vkh::BufferImageContextUtils::readbackBuffer<float>(
                core, wc.getCommandPool(), scratchBuffer, 0, sizeof(float) * samples);
        ChunkValidation &v = stats.validation;
        constexpr int S = Constants::CHUNK_SAMPLES;
        for (int z = 0; z < S; ++z) {
            for (int y = 0; y < S; ++y) {
                for (int x = 0; x < S; ++x) {
                    const float cpu = calc::chunk_sample({x, y, z}, origin, voxel, seed, params.hole);
                    const float g = gpu[static_cast<size_t>(x + S * (y + S * z))];
                    const float diff = std::abs(g - cpu);
                    ++v.samples;
                    v.maxAbsDiff = std::max(v.maxAbsDiff, diff);
                    if (diff > ChunkValidation::TOLERANCE_ABS + ChunkValidation::TOLERANCE_REL * std::abs(cpu)) {
                        ++v.overTolerance;
                    }
                    if ((g > 0) != (cpu > 0)) {
                        if (std::abs(cpu) < ChunkValidation::SIGN_EPSILON) ++v.signFlipsNearZero;
                        else ++v.signFlipsFar;
                    }
                }
            }
        }
    }

    void ChunkStreamer::validateFace(const uint32_t batchSlot, const ChunkPassParams &params) {
        vkh::Core &core = engine.getCore();
        const VkDeviceSize offset = sizeof(float) * (static_cast<VkDeviceSize>(batchSlot) * chunkScratchCount() +
                                                     chunkSampleCount());
        const std::vector<float> gpu = vkh::BufferImageContextUtils::readbackBuffer<float>(
                core, wc.getCommandPool(), scratchBuffer, offset, sizeof(float) * faceSampleCount());
        const uint32_t face = params.b.z & 7u;
        const int axis = static_cast<int>(face >> 1);
        const int au = (axis + 1) % 3;
        const int av = (axis + 2) % 3;
        const float voxel = params.origin.w;
        ChunkValidation &v = stats.faceValidation;
        constexpr int F = Constants::FACE_SAMPLES;
        for (int j = 0; j < F; ++j) {
            for (int i = 0; i < F; ++i) {
                glm::ivec3 h(0);
                h[axis] = (face & 1u) ? Constants::CHUNK_CELLS * 2 : 0;
                h[au] = i;
                h[av] = j;
                const glm::vec3 p = glm::vec3(params.origin) + glm::vec3(h) * (voxel * 0.5f);
                const float cpu = calc::terrain_density(p, seed, calc::finest_voxel_at(p, voxel, params.hole));
                const float g = gpu[static_cast<size_t>(i + F * j)];
                const float diff = std::abs(g - cpu);
                ++v.samples;
                v.maxAbsDiff = std::max(v.maxAbsDiff, diff);
                if (diff > ChunkValidation::TOLERANCE_ABS + ChunkValidation::TOLERANCE_REL * std::abs(cpu)) {
                    ++v.overTolerance;
                }
                if ((g > 0) != (cpu > 0)) {
                    if (std::abs(cpu) < ChunkValidation::SIGN_EPSILON) ++v.signFlipsNearZero;
                    else ++v.signFlipsFar;
                }
            }
        }
    }

    ChunkStreamer::CrackReport ChunkStreamer::checkCracks(const glm::dvec3 &camera) {
        vkh::Core &core = engine.getCore();
        core.getLogicalDevice().waitDeviceIdle();
        uint32_t extent = 0, vertexExtent = 0;
        for (const Chunk &chunk: resident | std::views::values) {
            if (chunk.slot == UINT32_MAX) continue;
            extent = std::max(extent, chunk.poolOffset + chunk.triangles);
            vertexExtent = std::max(vertexExtent, chunk.vertexOffset + chunk.vertices);
        }
        CrackReport report;
        if (extent == 0) {
            return report;
        }
        const std::vector<PackedVertex> vertexData = vkh::BufferImageContextUtils::readbackBuffer<PackedVertex>(
                core, wc.getCommandPool(), vertexBuffer, 0, sizeof(PackedVertex) * vertexExtent);
        const std::vector<uint16_t> indexData = vkh::BufferImageContextUtils::readbackBuffer<uint16_t>(
                core, wc.getCommandPool(), indexBuffer, 0, sizeof(uint16_t) * 3ull * extent);

        // Vertices of neighbouring chunks are computed in different chunk-local frames, so equal points can differ
        // by float rounding (well below a millimetre). Weld within WELD metres through a spatial hash.
        constexpr double WELD = 0.002;
        constexpr double CELL = 0.004;
        struct IVec3Hash {
            size_t operator()(const glm::i64vec3 &v) const {
                return static_cast<size_t>(v.x * 73856093ll ^ v.y * 19349663ll ^ v.z * 83492791ll);
            }
        };
        std::unordered_map<glm::i64vec3, std::vector<uint32_t>, IVec3Hash> grid;
        std::vector<glm::dvec3> welded;
        auto weld = [&](const glm::dvec3 &p) -> uint32_t {
            const glm::i64vec3 c = glm::i64vec3(glm::floor(p / CELL));
            for (int dz = -1; dz <= 1; ++dz)
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        const auto it = grid.find(c + glm::i64vec3(dx, dy, dz));
                        if (it == grid.end()) continue;
                        for (const uint32_t id: it->second) {
                            if (glm::distance(welded[id], p) <= WELD) return id;
                        }
                    }
            const auto id = static_cast<uint32_t>(welded.size());
            welded.push_back(p);
            grid[c].push_back(id);
            return id;
        };

        std::unordered_map<uint64_t, uint32_t> edges;
        std::unordered_map<uint64_t, glm::dvec3> edgeMid;
        for (const auto &[key, chunk]: resident) {
            if (chunk.slot == UINT32_MAX) continue;
            const glm::dvec3 origin = glm::dvec3(key.coord) * chunkSize(key.level);
            for (uint32_t t = 0; t < chunk.triangles; ++t) {
                uint32_t id[3];
                glm::dvec3 p[3];
                for (int k = 0; k < 3; ++k) {
                    const uint16_t index = indexData[(static_cast<size_t>(chunk.poolOffset) + t) * 3 + k];
                    if (index >= chunk.vertices) ++report.badIndices;
                    p[k] = origin + glm::dvec3(vertexData[chunk.vertexOffset + std::min<uint32_t>(index, chunk.vertices - 1)].local);
                    id[k] = weld(p[k]);
                }
                ++report.triangles;
                if (id[0] == id[1] || id[1] == id[2] || id[0] == id[2]) {
                    ++report.degenerate; // zero-length edge: the triangle collapses onto the edge it shares
                }
                for (int k = 0; k < 3; ++k) {
                    const uint32_t a = id[k], b = id[(k + 1) % 3];
                    if (a == b) continue;
                    const uint64_t e = static_cast<uint64_t>(std::min(a, b)) << 32 | std::max(a, b);
                    ++edges[e];
                    edgeMid.emplace(e, (p[k] + p[(k + 1) % 3]) * 0.5);
                }
            }
        }
        // LOD boundary = surface of each level's hole box
        auto onLodBoundary = [&](const glm::dvec3 &m) {
            for (int level = finestLevel() + 1; level < levels; ++level) {
                const double size = chunkSize(level);
                const glm::dvec3 lo = (glm::floor(camera / size) - 2.0) * size;
                const glm::dvec3 hi = lo + Constants::HOLE_CHUNKS * size;
                const double tol = voxelSize(level);
                const bool inside = glm::all(glm::greaterThanEqual(m, lo - tol)) &&
                                    glm::all(glm::lessThanEqual(m, hi + tol));
                const glm::dvec3 dLo = glm::abs(m - lo), dHi = glm::abs(m - hi);
                const double nearest = std::min({dLo.x, dLo.y, dLo.z, dHi.x, dHi.y, dHi.z});
                if (inside && nearest <= tol) return true;
            }
            return false;
        };
        FILE *dump = nullptr;
        if (const char *path = std::getenv("BIOME_SIM_CRACK_DUMP")) {
            dump = std::fopen(path, "w");
            for (const auto &key: resident | std::views::keys) {
                std::fprintf(dump, "C %d %d %d %d %u %u\n", key.coord.x, key.coord.y, key.coord.z, key.level,
                             key.holeRelation, transitionCode(key.holeRelation));
            }
        }
        for (const auto &[e, count]: edges) {
            if (count != 1) continue;
            const bool lod = onLodBoundary(edgeMid[e]);
            if (lod) ++report.openOnLodBoundary;
            else ++report.openElsewhere;
            if (dump) {
                const glm::dvec3 a = welded[e >> 32], b = welded[e & 0xFFFFFFFFu];
                std::fprintf(dump, "%c %.4f %.4f %.4f %.4f %.4f %.4f\n", lod ? 'E' : 'O', a.x, a.y, a.z, b.x, b.y, b.z);
            }
        }
        if (dump) std::fclose(dump);
        return report;
    }

    uint32_t ChunkStreamer::writeInstances(const uint32_t frameIndex, const glm::ivec3 &cameraChunk0) const {
        VkAccelerationStructureInstanceKHR *dst = accel->instances(frameIndex);
        uint32_t count = 0;
        for (const auto &[key, chunk]: resident) {
            if (!chunk.blas.valid() || count >= Constants::MAX_CHUNK_SLOTS) {
                continue;
            }
            dst[count++] = vkh::AccelerationStructureUtils::makeInstance(
                    chunk.blas, chunkOrigin(key.coord, key.level, cameraChunk0), chunk.slot, Constants::TERRAIN_RAY_MASK);
        }
        return count;
    }

    std::vector<ChunkStreamer::ResidentChunk> ChunkStreamer::residentChunks(const int level) const {
        std::vector<ResidentChunk> out;
        for (const auto &[key, chunk]: resident) {
            if (key.level == level && chunk.slot != UINT32_MAX && chunk.triangles > 0) {
                out.push_back({key.coord, chunk.slot, chunk.triangles, chunk.blas.valid()});
            }
        }
        return out;
    }

    uint32_t ChunkStreamer::writeDraws(const uint32_t frameIndex, const glm::mat4 &viewProjRelative,
                                       const glm::dvec3 &camera) {
        // frustum planes (Gribb-Hartmann), Vulkan clip space 0 <= z <= w
        const glm::mat4 &m = viewProjRelative;
        auto row = [&m](const int i) { return glm::vec4(m[0][i], m[1][i], m[2][i], m[3][i]); };
        const glm::vec4 planes[6] = {row(3) + row(0), row(3) - row(0), row(3) + row(1),
                                     row(3) - row(1), row(2),          row(3) - row(2)};

        visibleDraws.clear();
        for (const auto &[key, chunk]: resident) {
            if (chunk.slot == UINT32_MAX) {
                continue;
            }
            const double size = chunkSize(key.level);
            const glm::vec3 lo = glm::vec3(glm::dvec3(key.coord) * size - camera);
            const glm::vec3 hi = lo + static_cast<float>(size);
            bool inside = true;
            for (const glm::vec4 &p: planes) {
                const glm::vec3 positive = {p.x >= 0 ? hi.x : lo.x, p.y >= 0 ? hi.y : lo.y, p.z >= 0 ? hi.z : lo.z};
                if (glm::dot(glm::vec3(p), positive) + p.w < 0) {
                    inside = false;
                    break;
                }
            }
            if (!inside) {
                continue;
            }
            // distance to the box: 0 for the chunk that contains the camera
            const glm::vec3 outside = glm::max(glm::max(lo, -hi), glm::vec3(0.0f));
            visibleDraws.push_back({.distance2 = glm::dot(outside, outside),
                                    .command = {.indexCount = chunk.triangles * 3,
                                                .instanceCount = 1,
                                                .firstIndex = chunk.poolOffset * 3,
                                                .vertexOffset = static_cast<int32_t>(chunk.vertexOffset),
                                                .firstInstance = chunk.slot}});
        }
        // near to far: hidden terrain fails the depth test before its expensive fragment shader runs
        std::ranges::sort(visibleDraws, {}, &VisibleDraw::distance2);
        auto *commands = reinterpret_cast<VkDrawIndexedIndirectCommand *>(drawBuffer.mappedMemory +
                                                                   drawOffset(frameIndex));
        std::ranges::transform(visibleDraws, commands, &VisibleDraw::command);
        stats.visible = static_cast<uint32_t>(visibleDraws.size());
        return stats.visible;
    }
} // namespace merutilm::biome
