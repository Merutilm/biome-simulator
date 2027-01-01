//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#include "ChunkStreamer.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <ranges>
#include <cstdio>
#include <vulkan-helper/util/BufferImageContextUtils.hpp>
#include <vulkan-helper/util/Constants.hpp>

namespace merutilm::biome {

    uint32_t ChunkStreamer::poolTriangleCapacity(vkh::Core &core) {
        const uint64_t maxRange = core.getPhysicalDeviceLoader().getPhysicalDeviceProperties().limits.maxStorageBufferRange;
        return static_cast<uint32_t>(std::min<uint64_t>(Constants::POOL_TRIANGLES, maxRange / (3 * sizeof(uint16_t))));
    }

    uint32_t ChunkStreamer::poolVertexCapacity(vkh::Core &core) {
        const uint64_t maxRange = core.getPhysicalDeviceLoader().getPhysicalDeviceProperties().limits.maxStorageBufferRange;
        return static_cast<uint32_t>(std::min<uint64_t>(Constants::POOL_VERTICES, maxRange / sizeof(PackedVertex)));
    }

    ChunkStreamer::ChunkStreamer(vkh::Engine &engine, vkh::WindowContext &wc, DrainageBuffer &waterNet) :
        engine(engine), wc(wc), waterNet(waterNet),
        pools(poolTriangleCapacity(engine.getCore()), poolVertexCapacity(engine.getCore())) {
        vkh::Core &core = engine.getCore();
        constexpr VkMemoryPropertyFlags HOST = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        vertexBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(PackedVertex) * static_cast<VkDeviceSize>(pools.getVertexCapacity()),
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | vkh::AccelerationStructureUtils::GEOMETRY_INPUT_USAGE,
                       .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                       .sharedByQueues = true});
        indexBuffer = vkh::BufferContext::createContext(
                core, {.size = 3ull * sizeof(uint16_t) * pools.getTriangleCapacity(),
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                                vkh::AccelerationStructureUtils::GEOMETRY_INPUT_USAGE,
                       .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                       .sharedByQueues = true});
        tableBuffer = vkh::BufferContext::createContext(core, {.size = sizeof(ChunkEntry) * Constants::MAX_CHUNK_SLOTS,
                                                               .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                                               .properties = HOST});
        drawBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(VkDrawIndexedIndirectCommand) * Constants::MAX_CHUNK_SLOTS *
                               vkh::Constants::MAX_FRAMES_IN_FLIGHT,
                       .usage = VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                       .properties = HOST});
        vkh::BufferContext::mapMemory(core, tableBuffer);
        vkh::BufferContext::mapMemory(core, drawBuffer);

        accel = std::make_unique<TerrainAccel>(engine);
        generator = std::make_unique<ChunkGenerator>(engine, wc, waterNet, pools, vertexBuffer, indexBuffer);
    }

    ChunkStreamer::~ChunkStreamer() {
        reset(seed);
        accel.reset();
        generator.reset();
        for (auto *buffer: {&vertexBuffer, &indexBuffer, &tableBuffer, &drawBuffer}) {
            vkh::BufferContext::destroyContext(engine.getCore(), *buffer);
        }
    }

    int32_t ChunkStreamer::levelsForViewDistance(const double viewDistance) {
        // outermost half extent = RING_HALF * CHUNK_SIZE0 * 2^(levels - 1) >= view distance
        const double firstHalf = Constants::RING_HALF * Constants::CHUNK_SIZE0;
        const int32_t needed = static_cast<int32_t>(std::ceil(std::log2(std::max(1.0, viewDistance / firstHalf)))) + 1;
        return std::clamp(needed, 1, Constants::MAX_LEVELS);
    }

    void ChunkStreamer::reset(const uint32_t newSeed) {
        finishWork();
        engine.getCore().getLogicalDevice().waitDeviceIdle();
        for (Chunk &chunk: resident | std::views::values) {
            destroy(chunk);
        }
        for (Retired &r: retired) {
            destroy(r.chunk);
        }
        resident.clear();
        sunk.clear();
        retired.clear();
        desired.clear();
        queue.clear();
        deferred.clear();
        pools.clear();
        planner.forget();
        generator->restartValidation();
        plan = {};
        seed = newSeed;
        moved = true;
        stale = false;
        stats = {};
    }

    void ChunkStreamer::finishWork() {
        if (nextPlan.valid()) static_cast<void>(nextPlan.get());
        if (!batch.valid()) return;
        GeneratedBatch finished = batch.get();
        for (Chunk &chunk: finished.chunks) {
            destroy(chunk);
        }
    }

    bool ChunkStreamer::idle() const { return planned() && queue.empty() && !batch.valid(); }

    bool ChunkStreamer::planned() const {
        const glm::ivec3 cameraChunk = {floorDiv(lastCamera.x, Constants::CHUNK_SIZE0), floorDiv(lastCamera.y, Constants::CHUNK_SIZE0),
                                        floorDiv(lastCamera.z, Constants::CHUNK_SIZE0)};
        return plan.seed == seed && plan.levels == levels && plan.cameraChunk == cameraChunk && std::max(plan.finestLevel, 0) == fastestLevel;
    }

    void ChunkStreamer::measureSpeed(const glm::dvec3 &camera) {
        // m/s: a jump to another place, not a flight
        constexpr double JUMP = 20000.0;

        // s until a change of the speed is noticed for the most part
        constexpr double REACTION = 0.3;
        const auto now = std::chrono::steady_clock::now();
        const double dt = std::clamp(std::chrono::duration<double>(now - lastUpdate).count(), 1e-4, 1.0);
        const double current = glm::distance(camera, lastCamera) / dt;
        speed = current > JUMP ? 0.0 : glm::mix(speed, current, 1.0 - std::exp(-dt / REACTION));
        moved = moved || camera != lastCamera;
        lastCamera = camera;
        lastUpdate = now;

        // back to a finer level only well below its limit
        const auto levelFor = [this](const double v) {
            return std::clamp(static_cast<int32_t>(std::ceil(std::log2(std::max(v, 1.0) / LEVEL_SPEED))), 0, levels - 1);
        };
        fastestLevel = std::clamp(fastestLevel, levelFor(speed), levelFor(speed * 1.5));
    }

    void ChunkStreamer::updatePlan(const glm::dvec3 &camera, const bool wait) {
        const auto receive = [this] {
            std::optional<RingPlan> next = nextPlan.get();
            if (!next) return;
            plan = std::move(*next);
            desired = {plan.chunks.begin(), plan.chunks.end()};
            queue.clear();
            std::ranges::copy_if(plan.chunks, std::back_inserter(queue), [this](const ChunkKey &key) { return !resident.contains(key); });

            // not resident: queued again if still desired
            deferred.clear();
            stale = true;
            retireUndesired(true);
            sinkReplaced();
        };
        if (nextPlan.valid() && (wait || nextPlan.wait_for(std::chrono::seconds(0)) == std::future_status::ready)) receive();
        if (!nextPlan.valid() && (moved || !planned() || planner.busy())) {
            moved = false;
            nextPlan = std::async(std::launch::async, &RingPlanner::plan, &planner, camera, seed, levels, fastestLevel);
            if (wait) receive();
        }
    }

    void ChunkStreamer::updateBatch(const double budgetMs, const bool wait) {
        const auto receive = [this, budgetMs] {
            const GeneratedBatch finished = batch.get();
            install(finished);

            // at most twice as many at once: the next chunks may be the expensive ones of the caves
            const double count = static_cast<double>(finished.keys.size());
            batchSize = std::clamp(count * std::min(budgetMs / finished.milliseconds, 2.0), 2.0, static_cast<double>(Constants::BATCH_CHUNKS));
        };
        if (batch.valid() && (wait || batch.wait_for(std::chrono::seconds(0)) == std::future_status::ready)) receive();
        if (batch.valid()) return;
        std::vector<ChunkKey> keys;
        while (!queue.empty() && keys.size() < static_cast<size_t>(batchSize)) {
            if (!resident.contains(queue.back())) keys.push_back(queue.back());
            queue.pop_back();
        }
        if (keys.empty()) return;
        batch = std::async(std::launch::async, &ChunkGenerator::generate, generator.get(), std::move(keys), seed);
        if (wait) receive();
    }

    void ChunkStreamer::update(const glm::dvec3 &camera, const double batchBudgetMs, const bool wait) {
        measureSpeed(camera);
        updatePlan(camera, wait);
        updateBatch(batchBudgetMs, wait);

        // only once everything desired is ready: avoids holes while rings move, unless there is no more place for them
        if (stale && ((queue.empty() && !batch.valid()) || pools.nearlyFull())) {
            retireUndesired(false);
            stale = false;
        }
        if (freeRetired() && queue.empty() && !deferred.empty()) {
            // one more try with the freed space, nearest first again
            queue.swap(deferred);
            std::ranges::reverse(queue);
        }
        stats.levels = static_cast<uint32_t>(levels);
        stats.speed = speed;
        stats.queued = static_cast<uint32_t>(queue.size());
        stats.resident = static_cast<uint32_t>(resident.size());
        stats.poolUsed = pools.getUsedTriangles();
        stats.poolCapacity = pools.getTriangleCapacity();
        stats.vertexPoolUsed = pools.getUsedVertices();
        stats.vertexPoolCapacity = pools.getVertexCapacity();
        stats.tlasBytes = accel->getTlasBytes();
    }

    void ChunkStreamer::install(const GeneratedBatch &finished) {
        auto *table = reinterpret_cast<ChunkEntry *>(tableBuffer.mappedMemory);
        for (size_t b = 0; b < finished.keys.size(); ++b) {
            const ChunkKey &key = finished.keys[b];
            const Chunk &chunk = finished.chunks[b];
            if (!chunk.placed) {
                deferred.push_back(key);
                continue;
            }
            if (chunk.meshed()) {
                const ChunkRange &range = chunk.range;
                table[range.slot] = {glm::ivec4(key.coord, key.level), glm::uvec4(range.vertexOffset, range.poolOffset, range.triangles, 0)};
                stats.triangles += range.triangles;
                stats.vertices += range.vertices;
                stats.blasBytes += chunk.blas.size();
                stats.trianglesPerLevel[std::max(key.level, 0)] += range.triangles;
                ++stats.meshedPerLevel[std::max(key.level, 0)];
                ++stats.meshed;
            }
            if (transitionCode(key.holeRelation) != Constants::NO_TRANSITION) ++stats.transitionChunks;
            stale = stale || !desired.contains(key);
            resident.emplace(key, chunk);
        }
        sinkReplaced();
        stats.lastBatchMs = finished.milliseconds;
        stats.lastBatchChunks = static_cast<uint32_t>(finished.keys.size());

        // the generator rests until the next batch
        stats.validation = generator->getValidation();
        stats.faceValidation = generator->getFaceValidation();
    }

    void ChunkStreamer::retireUndesired(const bool onlyOutside) {
        const auto leaves = [&](const ChunkKey &key) {
            if (desired.contains(key)) return false;
            const double size = chunkSize(key.level);
            const glm::dvec3 lowest = glm::dvec3(key.coord) * size;
            const bool outside = glm::any(glm::greaterThanEqual(lowest, plan.highest)) || glm::any(glm::lessThanEqual(lowest + size, plan.lowest));
            return outside || !onlyOutside;
        };
        for (auto it = resident.begin(); it != resident.end();) {
            const auto &[key, chunk] = *it;
            if (!leaves(key)) {
                ++it;
                continue;
            }
            if (chunk.meshed()) {
                stats.triangles -= chunk.range.triangles;
                stats.vertices -= chunk.range.vertices;
                stats.blasBytes -= chunk.blas.size();
                stats.trianglesPerLevel[std::max(key.level, 0)] -= chunk.range.triangles;
                --stats.meshedPerLevel[std::max(key.level, 0)];
                --stats.meshed;
                retired.push_back({chunk, drawnFrames});
            }
            if (transitionCode(key.holeRelation) != Constants::NO_TRANSITION) --stats.transitionChunks;
            sunk.erase(key);
            it = resident.erase(it);
        }
    }

    void ChunkStreamer::sinkReplaced() {
        if (!stale && sunk.empty()) return;
        MissingChunks missing(levels);
        for (const ChunkKey &key: desired) {
            if (!resident.contains(key)) missing.add(key);
        }
        auto *table = reinterpret_cast<ChunkEntry *>(tableBuffer.mappedMemory);
        for (const auto &[key, chunk]: resident) {
            const bool replaced = chunk.meshed() && !desired.contains(key) && !missing.overlap(key);
            if (replaced == sunk.contains(key)) continue;
            if (replaced) sunk.insert(key);
            else sunk.erase(key);
            table[chunk.range.slot].mesh.w = replaced ? 1u : 0u;
        }
    }

    bool ChunkStreamer::freeRetired() {
        const auto unused = [this](const Retired &r) { return drawnFrames >= r.lastFrame + vkh::Constants::MAX_FRAMES_IN_FLIGHT; };
        const auto kept = std::partition(retired.begin(), retired.end(), unused);
        for (auto it = retired.begin(); it != kept; ++it) {
            destroy(it->chunk);
        }
        const bool any = kept != retired.begin();
        retired.erase(retired.begin(), kept);
        return any;
    }

    void ChunkStreamer::destroy(Chunk &chunk) {
        if (!chunk.meshed()) return;
        pools.release(chunk.range);
        vkh::AccelerationStructureContext::destroyContext(engine.getCore(), chunk.blas);
        chunk = {};
    }

    ChunkStreamer::CrackReport ChunkStreamer::checkCracks(const glm::dvec3 &camera) {
        vkh::Core &core = engine.getCore();
        finishWork();
        core.getLogicalDevice().waitDeviceIdle();
        uint32_t extent = 0, vertexExtent = 0;
        for (const Chunk &chunk: resident | std::views::values) {
            if (!chunk.meshed()) continue;
            extent = std::max(extent, chunk.range.poolOffset + chunk.range.triangles);
            vertexExtent = std::max(vertexExtent, chunk.range.vertexOffset + chunk.range.vertices);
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
            for (int32_t dz = -1; dz <= 1; ++dz)
                for (int32_t dy = -1; dy <= 1; ++dy)
                    for (int32_t dx = -1; dx <= 1; ++dx) {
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
            if (!chunk.meshed()) continue;
            const glm::dvec3 origin = glm::dvec3(key.coord) * chunkSize(key.level);
            for (uint32_t t = 0; t < chunk.range.triangles; ++t) {
                uint32_t id[3];
                glm::dvec3 p[3];
                for (uint32_t k = 0; k < 3; ++k) {
                    const uint16_t index = indexData[(static_cast<size_t>(chunk.range.poolOffset) + t) * 3 + k];
                    if (index >= chunk.range.vertices) ++report.badIndices;
                    p[k] = origin + glm::dvec3(vertexData[chunk.range.vertexOffset + std::min<uint32_t>(index, chunk.range.vertices - 1)].local);
                    id[k] = weld(p[k]);
                }
                ++report.triangles;
                if (id[0] == id[1] || id[1] == id[2] || id[0] == id[2]) {
                    ++report.degenerate; // zero-length edge: the triangle collapses onto the edge it shares
                }
                for (uint32_t k = 0; k < 3; ++k) {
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
            for (int32_t level = plan.finestLevel + 1; level < levels; ++level) {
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
            const bool stays = !stale || desired.contains(key);

            // as terrain.vert draws it
            glm::vec3 origin = chunkOrigin(key.coord, key.level, cameraChunk0);
            if (sunk.contains(key)) origin.y -= voxelSize(key.level);
            dst[count++] = vkh::AccelerationStructureUtils::makeInstance(chunk.blas, origin, chunk.range.slot,
                                                                         stays ? Constants::TERRAIN_RAY_MASK | Constants::PLANNED_RAY_MASK : Constants::TERRAIN_RAY_MASK);
        }
        return count;
    }

    std::vector<ChunkStreamer::ResidentChunk> ChunkStreamer::residentChunks(const int32_t level) const {
        // is the chunk so far above it still to come?
        const auto missing = [this](ChunkKey key, const int32_t above) {
            key.coord.y += above;
            return desired.contains(key) && !resident.contains(key);
        };
        std::vector<ResidentChunk> out;
        for (const auto &[key, chunk]: resident) {
            if (key.level == level && chunk.meshed() && chunk.range.triangles > 0) {
                // one that leaves the plan lies under the coarser ones that replace it
                bool roofKnown = !stale || desired.contains(key);
                for (int32_t above = 1; above <= ROOF_CHUNKS; ++above) roofKnown = roofKnown && !missing(key, above);
                out.push_back({key.coord, chunk.range.slot, chunk.range.triangles, chunk.blas.valid(), roofKnown});
            }
        }
        return out;
    }

    uint32_t ChunkStreamer::writeDraws(const uint32_t frameIndex, const glm::mat4 &viewProjRelative,
                                       const glm::dvec3 &camera) {
        ++drawnFrames;

        // frustum planes (Gribb-Hartmann), Vulkan clip space 0 <= z <= w
        const glm::mat4 &m = viewProjRelative;
        auto row = [&m](const int32_t i) { return glm::vec4(m[0][i], m[1][i], m[2][i], m[3][i]); };
        const glm::vec4 planes[6] = {row(3) + row(0), row(3) - row(0), row(3) + row(1),
                                     row(3) - row(1), row(2),          row(3) - row(2)};

        visibleDraws.clear();
        for (const auto &[key, chunk]: resident) {
            if (!chunk.meshed()) {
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
                                    .command = {.indexCount = chunk.range.triangles * 3,
                                                .instanceCount = 1,
                                                .firstIndex = chunk.range.poolOffset * 3,
                                                .vertexOffset = static_cast<int32_t>(chunk.range.vertexOffset),
                                                .firstInstance = chunk.range.slot}});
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
