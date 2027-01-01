//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#include "GrassSystem.hpp"
#include "../render/MammalBuffer.hpp"
#include "../terrain/Density.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vulkan-helper/engine/executor/ScopedPipelineBarrierRecorder.hpp>
#include <vulkan-helper/util/Constants.hpp>

namespace merutilm::biome {

    GrassSystem::GrassSystem(vkh::Engine &engine, vkh::WindowContext &wc, ChunkStreamer &streamer,
                             const uint32_t worldSeed) : engine(engine), wc(wc), slots(SLOTS) {
        vkh::Core &core = engine.getCore();
        constexpr VkMemoryPropertyFlags HOST = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        constexpr uint32_t FRAMES = vkh::Constants::MAX_FRAMES_IN_FLIGHT;
        variantBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(VegetationVertex) * GRASS_VARIANTS * VERTICES_PER_TUFT,
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, .properties = HOST});
        tuftBuffer = vkh::BufferContext::createContext(
                core, {.size = 16ull * SLOTS * SLOT_CAPACITY, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                       .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});
        slotChunkBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(glm::ivec4) * SLOTS, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, .properties = HOST});
        slotActiveBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(uint32_t) * SLOTS * FRAMES, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                       .properties = HOST});
        counterBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(uint32_t) * SLOTS, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, .properties = HOST});
        visibleBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(uint32_t) * WORDS_PER_VISIBLE * MAX_VISIBLE * FRAMES, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                       .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});
        commandBuffer = vkh::BufferContext::createContext(
                core, {.size = COMMAND_STRIDE * FRAMES,
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                       .properties = HOST});
        troddenBuffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(Press) * TroddenMap::SIDE * TroddenMap::SIDE,
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                       .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});
        for (auto *b: {&variantBuffer, &slotChunkBuffer, &slotActiveBuffer, &counterBuffer, &commandBuffer}) {
            vkh::BufferContext::mapMemory(core, *b);
            std::memset(b->mappedMemory, 0, b->bufferSize);
        }
        auto *out = reinterpret_cast<VegetationVertex *>(variantBuffer.mappedMemory);
        for (uint32_t v = 0; v < GRASS_VARIANTS; ++v) {
            const VegetationMesh tuft = generateGrassTuft(worldSeed, v);
            for (uint32_t i = 0; i < VERTICES_PER_TUFT; ++i) out[v * VERTICES_PER_TUFT + i] = tuft.vertices[tuft.indices[i]];
        }
        for (SlotState &s: slots) s = {glm::ivec3(0), UINT32_MAX, false, 0, 0};

        generatePass = vkh::ComputePipelineConfigurator::createComputePipeline<CPCGrassGenerate>(configurators, engine, wc);
        cullPass = vkh::ComputePipelineConfigurator::createComputePipeline<CPCGrassCull>(configurators, engine, wc);
        generatePass->bindBuffers({&streamer.getVertexBuffer(), &streamer.getIndexBuffer(), &streamer.getTableBuffer(),
                                   &tuftBuffer, &counterBuffer, &streamer.getWaterNet()},
                                  streamer.getAccel().tlasHandles());
        cullPass->bindBuffers({&tuftBuffer, &slotChunkBuffer, &slotActiveBuffer, &counterBuffer, &visibleBuffer,
                               &commandBuffer, &troddenBuffer, &MammalBuffer::get().getShades()});
    }

    GrassSystem::~GrassSystem() {
        vkh::Core &core = engine.getCore();
        core.getLogicalDevice().waitDeviceIdle();
        configurators.clear();
        for (auto *b: {&variantBuffer, &tuftBuffer, &slotChunkBuffer, &slotActiveBuffer, &counterBuffer, &visibleBuffer,
                       &commandBuffer, &troddenBuffer}) {
            vkh::BufferContext::destroyContext(core, *b);
        }
    }

    void GrassSystem::update(const ChunkStreamer &streamer, const glm::dvec3 &camera) {
        const std::vector<ChunkStreamer::ResidentChunk> chunks = streamer.residentChunks(0);
        std::unordered_map<uint64_t, const ChunkStreamer::ResidentChunk *> wanted;
        const uint32_t seed = streamer.getSeed();
        for (const auto &c: chunks) {
            const glm::dvec3 centre = (glm::dvec3(c.coord) + 0.5) * static_cast<double>(Constants::CHUNK_SIZE0);
            const double d = glm::length(glm::dvec2(centre.x - camera.x, centre.z - camera.z)) - Constants::CHUNK_SIZE0 * 0.71;
            if (d >= RADIUS || !c.hasBlas) continue;
            // only chunks reaching the surface band (deep cave chunks would only burn slots on covered ground)
            float mountain;
            const float base = calc::base_height(glm::vec2(centre.x, centre.z), seed, &mountain);
            const double bottom = c.coord.y * static_cast<double>(Constants::CHUNK_SIZE0);
            if (bottom > base + 40.0 || bottom + Constants::CHUNK_SIZE0 < base - 40.0) continue;
            wanted[chunkKey(c.coord)] = &c;
        }
        // chunks generated without tufts: remembered while they stay (and keep their mesh)
        std::erase_if(emptyChunkTable, [&](const auto &kv) {
            const auto w = wanted.find(kv.first);
            return w == wanted.end() || w->second->slot != kv.second;
        });
        // slots whose generation finished with no tufts: release now, remember the chunk as empty
        const auto *counters = reinterpret_cast<const uint32_t *>(counterBuffer.mappedMemory);
        for (uint32_t s = 0; s < SLOTS; ++s) {
            SlotState &st = slots[s];
            if (st.active && frameNumber > st.generatedAt + vkh::Constants::MAX_FRAMES_IN_FLIGHT + 1 && counters[s] == 0) {
                emptyChunkTable[chunkKey(st.coord)] = st.tableSlot;
                slotByChunk.erase(chunkKey(st.coord));
                st.active = false;
                st.tableSlot = UINT32_MAX;
                st.freeAt = frameNumber + vkh::Constants::MAX_FRAMES_IN_FLIGHT + 1;
            }
        }
        // release slots whose chunk left (or got another table slot: remeshed)
        for (auto it = slotByChunk.begin(); it != slotByChunk.end();) {
            const auto w = wanted.find(it->first);
            SlotState &s = slots[it->second];
            if (w == wanted.end() || w->second->slot != s.tableSlot) {
                s.active = false;
                s.freeAt = frameNumber + vkh::Constants::MAX_FRAMES_IN_FLIGHT + 1;
                s.tableSlot = UINT32_MAX;
                it = slotByChunk.erase(it);
            } else {
                ++it;
            }
        }
        pending.clear();
        for (const auto &[key, c]: wanted) {
            // under a coarser mesh it would take open ground for the floor of a cave
            if (!slotByChunk.contains(key) && !emptyChunkTable.contains(key) && !c->covered) pending.push_back(*c);
        }
        std::sort(pending.begin(), pending.end(), [&](const auto &a, const auto &b) {
            const auto da = glm::length((glm::dvec3(a.coord) + 0.5) * static_cast<double>(Constants::CHUNK_SIZE0) - camera);
            const auto db = glm::length((glm::dvec3(b.coord) + 0.5) * static_cast<double>(Constants::CHUNK_SIZE0) - camera);
            return da < db;
        });
    }

    void GrassSystem::cmdFrame(const VkCommandBuffer cbh, const uint32_t frameIndex, const uint32_t seed,
                               const glm::ivec3 &cameraChunk, const glm::vec3 &cameraFrac,
                               const glm::mat4 &viewProjRelative, GrassMoment moment) {
        ++frameNumber;
        trodden.forget(moment.time);
        moment.trodden = trodden.empty() ? 0.0f : 1.0f;
        cmdUploadTrodden(cbh);
        {
            // TLAS build -> ray queries in the generation pass
            vkh::ScopedPipelineBarrierRecorder barrier(cbh);
            barrier.cmdMemoryBarrier(VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
                                     VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR,
                                     VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                                     VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        }
        auto *slotChunks = reinterpret_cast<glm::ivec4 *>(slotChunkBuffer.mappedMemory);
        auto *counters = reinterpret_cast<uint32_t *>(counterBuffer.mappedMemory);
        uint32_t generated = 0;
        for (auto it = pending.begin(); it != pending.end() && generated < GENERATIONS_PER_FRAME;) {
            uint32_t free = UINT32_MAX;
            for (uint32_t s = 0; s < SLOTS; ++s) {
                if (!slots[s].active && slots[s].tableSlot == UINT32_MAX && slots[s].freeAt <= frameNumber) {
                    free = s;
                    break;
                }
            }
            if (free == UINT32_MAX) break; // all slots busy: farther chunks wait
            SlotState &s = slots[free];
            s = {it->coord, it->slot, true, 0, frameNumber};
            slotByChunk[chunkKey(it->coord)] = free;
            counters[free] = 0; // no in-flight frame reads this slot (released >= MAX_FRAMES_IN_FLIGHT + 1 frames ago)
            slotChunks[free] = glm::ivec4(it->coord, 1);
            generatePass->setParams({glm::ivec4(it->coord, static_cast<int32_t>(it->slot)),
                                     glm::ivec4(cameraChunk, static_cast<int32_t>(seed)),
                                     glm::uvec4(free, it->triangles, SLOT_CAPACITY, 0)});
            generatePass->setGroupCount({(it->triangles + 63) / 64, 1, 1});
            generatePass->cmdRender(cbh, frameIndex, {});
            ++generated;
            it = pending.erase(it);
        }
        // this frame's active table
        auto *active = reinterpret_cast<uint32_t *>(slotActiveBuffer.mappedMemory) + frameIndex * SLOTS;
        stats.slotsUsed = 0;
        for (uint32_t s = 0; s < SLOTS; ++s) {
            active[s] = slots[s].active ? 1u : 0u;
            stats.slotsUsed += active[s];
        }
        stats.pending = static_cast<uint32_t>(pending.size());
        // draw command: 45 vertices, instances counted by the cull pass, first instance = this frame's list
        auto *cmd = reinterpret_cast<uint32_t *>(commandBuffer.mappedMemory + COMMAND_STRIDE * frameIndex);
        cmd[0] = VERTICES_PER_TUFT;
        cmd[1] = 0;
        cmd[2] = 0;
        cmd[3] = frameIndex * MAX_VISIBLE;
        cmd[4] = 0;
        {
            vkh::ScopedPipelineBarrierRecorder barrier(cbh);
            barrier.cmdMemoryBarrier(VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
                                     VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        }
        GrassCullParams params = {viewProjRelative, glm::ivec4(cameraChunk, static_cast<int32_t>(frameIndex)),
                                  glm::vec4(cameraFrac, RADIUS), glm::uvec4(SLOTS, SLOT_CAPACITY, MAX_VISIBLE, 0), moment};
        // groups in x: enough for the fullest slot (slots generated this frame: unknown yet, full capacity)
        uint32_t maxCount = generated > 0 ? SLOT_CAPACITY : 0;
        for (uint32_t s = 0; s < SLOTS; ++s) if (slots[s].active) maxCount = std::max(maxCount, std::min(counters[s], SLOT_CAPACITY));
        cullPass->setParams(params);
        cullPass->setGroupCount({std::max(1u, (maxCount + 255) / 256), SLOTS, 1});
        cullPass->cmdRender(cbh, frameIndex, {});
        {
            vkh::ScopedPipelineBarrierRecorder barrier(cbh);
            barrier.cmdMemoryBarrier(VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
                                     VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        }
        params.counts.w = 1;
        cullPass->setParams(params);
        cullPass->setGroupCount({1, 1, 1});
        cullPass->cmdRender(cbh, frameIndex, {});
        {
            vkh::ScopedPipelineBarrierRecorder barrier(cbh);
            barrier.cmdMemoryBarrier(VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_SHADER_READ_BIT,
                                     VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                     VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT);
        }
        uint64_t total = 0;
        for (uint32_t s = 0; s < SLOTS; ++s) if (slots[s].active) total += std::min(counters[s], SLOT_CAPACITY);
        stats.generatedTufts = total; // counters of slots generated this frame read 0 until the GPU finishes
    }

    void GrassSystem::cmdUploadTrodden(const VkCommandBuffer cbh) {
        const std::vector<TroddenMap::Span> changes = trodden.takeChanges();
        constexpr VkDeviceSize ROW = sizeof(Press) * TroddenMap::SIDE;
        const bool first = frameNumber == 1;
        if (changes.empty() && !first) return;
        {
            vkh::ScopedPipelineBarrierRecorder barrier(cbh);
            barrier.cmdMemoryBarrier(VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                     VK_PIPELINE_STAGE_TRANSFER_BIT);
        }
        if (first) {
            // nothing of the memory is known yet: the whole map, which then holds the changes, too
            for (uint32_t z = 0; z < TroddenMap::SIDE; ++z) {
                vkCmdUpdateBuffer(cbh, troddenBuffer.buffer, z * ROW, ROW, trodden.row(z));
            }
        } else {
            for (const TroddenMap::Span &span: changes) {
                vkCmdUpdateBuffer(cbh, troddenBuffer.buffer, span.row * ROW + span.first * sizeof(Press), span.count * sizeof(Press),
                                  trodden.row(span.row) + span.first);
            }
        }
        vkh::ScopedPipelineBarrierRecorder barrier(cbh);
        barrier.cmdMemoryBarrier(VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
    }
} // namespace merutilm::biome
