//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "ChunkGenerator.hpp"
#include "TransvoxelTables.hpp"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <vulkan-helper/engine/executor/ScopedNewCommandBufferExecutor.hpp>
#include <vulkan-helper/engine/executor/ScopedPipelineBarrierRecorder.hpp>
#include <vulkan-helper/util/BufferImageContextUtils.hpp>
#include "Density.hpp"

namespace merutilm::biome {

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
    } // namespace

    ChunkGenerator::ChunkGenerator(vkh::Engine &engine, vkh::WindowContext &wc, DrainageBuffer &waterNet, ChunkPools &pools,
                                   const vkh::BufferContext &vertexBuffer, const vkh::BufferContext &indexBuffer) :
        engine(engine), waterNet(waterNet), pools(pools), vertexBuffer(vertexBuffer), indexBuffer(indexBuffer),
        commandPool(engine.getCore(), vkh::QueueType::BACKGROUND_COMPUTE), blasBuilder(engine.getCore(), commandPool) {
        vkh::Core &core = engine.getCore();
        scratchBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(float) * chunkScratchCount() * Constants::BATCH_CHUNKS,
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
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
        cellTableBuffer = vkh::BufferContext::createContext(core, {.size = sizeof(TransvoxelTables),
                                                                   .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                                                   .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});
        {
            const vkh::ScopedNewCommandBufferExecutor executor(core, commandPool);

            // the largest size this command takes is 64 KiB
            vkCmdUpdateBuffer(executor.getCommandBuffer().getCommandBufferHandle(), cellTableBuffer.buffer, 0,
                              sizeof(TransvoxelTables), &TRANSVOXEL_TABLES);
        }
        densityPass = vkh::ComputePipelineConfigurator::createComputePipeline<CPCChunkDensity>(computeConfigurators,
                                                                                               engine, wc);
        extractPass = vkh::ComputePipelineConfigurator::createComputePipeline<CPCChunkExtract>(computeConfigurators,
                                                                                               engine, wc);
        densityPass->bindBuffers({&scratchBuffer, &waterNet.getBuffer()});
        extractPass->bindBuffers({&scratchBuffer, &vertexBuffer, &countBuffer, &indexBuffer, &edgeBuffer, &cellTableBuffer});
    }

    ChunkGenerator::~ChunkGenerator() {
        computeConfigurators.clear();
        for (auto *buffer: {&scratchBuffer, &edgeBuffer, &countBuffer, &cellTableBuffer}) {
            vkh::BufferContext::destroyContext(engine.getCore(), *buffer);
        }
    }

    void ChunkGenerator::restartValidation() {
        validatedBatches = 0;
        validation = {};
        faceValidation = {};
    }

    GeneratedBatch ChunkGenerator::generate(std::vector<ChunkKey> keys, const uint32_t seed) {
        const auto begin = std::chrono::steady_clock::now();
        vkh::Core &core = engine.getCore();
        GeneratedBatch result = {.keys = std::move(keys)};
        const std::vector<ChunkKey> &batch = result.keys;
        result.chunks.resize(batch.size());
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
        auto extractParams = [&](const uint32_t b, const uint32_t mode, const ChunkRange &chunk) {
            ChunkPassParams params = paramsFor(b, mode, chunk.poolOffset, chunk.triangles);
            params.c = {chunk.vertexOffset, chunk.vertices, 0, 0};
            return params;
        };
        // shared edge vertices of the batch (they must be complete before any regular cell indexes them)
        auto recordEdges = [&](const VkCommandBuffer cbh, const uint32_t b, const uint32_t writeBit, const ChunkRange &chunk) {
            extractPass->setGroupCount({DENSITY_GROUPS, DENSITY_GROUPS, DENSITY_GROUPS}); // 33^3 lattice points
            extractPass->setParams(extractParams(b, writeBit | ExtractMode::EDGES, chunk));
            extractPass->cmdRender(cbh, 0, {});
        };
        // regular cells, then the transition cells of the chunk's transition face (same counters)
        auto recordCells = [&](const VkCommandBuffer cbh, const uint32_t b, const uint32_t writeBit, const ChunkRange &chunk) {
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
            // the net is not replaced meanwhile
            const std::lock_guard lock(waterNet.getMutex());
            const vkh::ScopedNewCommandBufferExecutor executor(core, commandPool);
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
                recordEdges(cbh, b, 0, ChunkRange{});
                recordCells(cbh, b, 0, ChunkRange{});
            }
        }
        const std::vector<uint32_t> counts = vkh::BufferImageContextUtils::readbackBuffer<uint32_t>(core, commandPool, countBuffer);

        if (validatedBatches < ChunkValidation::VALIDATED_BATCHES) {
            validateSlot0(paramsFor(0, 0, 0, 0));
            ++validatedBatches;
        }
        // CPU check of the first transition faces (positions, hole cave weight)
        for (uint32_t b = 0; b < batch.size() && faceValidation.samples < 4ull * faceSampleCount(); ++b) {
            if (hasTransition(b)) {
                validateFace(b, paramsFor(b, 0, 0, 0));
            }
        }
        allocate(result.chunks, counts);

        // pass 2: write triangles into the allocated ranges
        {
            const vkh::ScopedNewCommandBufferExecutor executor(core, commandPool);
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
                if (result.chunks[b].range.slot != UINT32_MAX) {
                    recordEdges(cbh, b, ExtractMode::WRITE, result.chunks[b].range);
                }
            }
            {
                vkh::ScopedPipelineBarrierRecorder barrier(cbh); // edge table + vertex counters -> cell passes
                barrier.cmdMemoryBarrier(VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
                                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
            }
            for (uint32_t b = 0; b < batch.size(); ++b) {
                if (result.chunks[b].range.slot != UINT32_MAX) {
                    recordCells(cbh, b, ExtractMode::WRITE, result.chunks[b].range);
                }
            }
        }

        buildBlas(result.chunks);
        result.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
        return result;
    }

    void ChunkGenerator::allocate(std::vector<Chunk> &chunks, const std::vector<uint32_t> &counts) {
        for (size_t b = 0; b < chunks.size(); ++b) {
            const uint32_t vertices = counts[2 * b];
            const uint32_t triangles = counts[2 * b + 1];
            const bool fits = vertices <= Constants::MAX_CHUNK_VERTICES;
            if (!fits) std::printf("[streamer] chunk with %u vertices exceeds uint16 indices, skipped\n", vertices);
            if (triangles > 0 && fits) {
                const std::optional<ChunkRange> range = pools.allocate(vertices, triangles);
                chunks[b].placed = range.has_value();
                chunks[b].range = range.value_or(ChunkRange{});
            }
        }
    }

    void ChunkGenerator::buildBlas(std::vector<Chunk> &chunks) {
        vkh::Core &core = engine.getCore();
        const VkDeviceAddress vertexBase = vkh::BufferContext::getDeviceAddress(core, vertexBuffer);
        const VkDeviceAddress indexBase = vkh::BufferContext::getDeviceAddress(core, indexBuffer);
        std::vector<vkh::TriangleGeometry> geometries;
        std::vector<Chunk *> owners;
        for (Chunk &chunk: chunks) {
            if (!chunk.meshed()) continue;
            const ChunkRange &in = chunk.range;
            geometries.push_back({.vertexAddress = vertexBase + static_cast<VkDeviceAddress>(in.vertexOffset) * sizeof(PackedVertex),
                                  .vertexStride = sizeof(PackedVertex),
                                  .maxVertex = in.vertices - 1,
                                  .vertexFormat = VK_FORMAT_R32G32B32_SFLOAT,
                                  .indexAddress = indexBase + static_cast<VkDeviceAddress>(in.poolOffset) * 3 * sizeof(uint16_t),
                                  .indexType = VK_INDEX_TYPE_UINT16,
                                  .primitiveCount = in.triangles,
                                  .flags = VK_GEOMETRY_OPAQUE_BIT_KHR});
            owners.push_back(&chunk);
        }
        const std::vector<vkh::AccelerationStructureContext> built = blasBuilder.build(geometries);
        for (size_t i = 0; i < owners.size(); ++i) {
            owners[i]->blas = built[i];
        }
    }

    void ChunkGenerator::validateSlot0(const ChunkPassParams &params) {
        const uint32_t samples = chunkSampleCount();
        const glm::vec3 origin = glm::vec3(params.origin);
        const float voxel = params.origin.w;
        const std::vector<float> gpu = vkh::BufferImageContextUtils::readbackBuffer<float>(
                engine.getCore(), commandPool, scratchBuffer, 0, sizeof(float) * samples);
        ChunkValidation &v = validation;
        constexpr uint32_t S = Constants::CHUNK_SAMPLES;
        for (uint32_t z = 0; z < S; ++z) {
            for (uint32_t y = 0; y < S; ++y) {
                for (uint32_t x = 0; x < S; ++x) {
                    const float cpu = calc::chunk_sample({x, y, z}, origin, voxel, params.a.x, params.hole);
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

    void ChunkGenerator::validateFace(const uint32_t batchSlot, const ChunkPassParams &params) {
        const VkDeviceSize offset = sizeof(float) * (static_cast<VkDeviceSize>(batchSlot) * chunkScratchCount() +
                                                     chunkSampleCount());
        const std::vector<float> gpu = vkh::BufferImageContextUtils::readbackBuffer<float>(
                engine.getCore(), commandPool, scratchBuffer, offset, sizeof(float) * faceSampleCount());
        const uint32_t face = params.b.z & 7u;
        const int32_t axis = static_cast<int32_t>(face >> 1);
        const int32_t au = (axis + 1) % 3;
        const int32_t av = (axis + 2) % 3;
        const float voxel = params.origin.w;
        ChunkValidation &v = faceValidation;
        constexpr int32_t F = Constants::FACE_SAMPLES;
        for (int32_t j = 0; j < F; ++j) {
            for (int32_t i = 0; i < F; ++i) {
                glm::ivec3 h(0);
                h[axis] = (face & 1u) ? Constants::CHUNK_CELLS * 2 : 0;
                h[au] = i;
                h[av] = j;
                const glm::vec3 p = glm::vec3(params.origin) + glm::vec3(h) * (voxel * 0.5f);
                const float cpu = calc::terrain_density(p, params.a.x, calc::finest_voxel_at(p, voxel, params.hole));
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
} // namespace merutilm::biome
