//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "DrainageBuffer.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vulkan-helper/engine/executor/ScopedNewCommandBufferExecutor.hpp>
#include <vulkan-helper/engine/executor/ScopedPipelineBarrierRecorder.hpp>
#include <vulkan-helper/util/BufferImageContextUtils.hpp>
#include "terrain/Drainage.hpp"

namespace merutilm::biome {

    DrainageBuffer::DrainageBuffer(vkh::Engine &engine, vkh::WindowContext &wc, const int side) : engine(engine), wc(wc), side(side) {
        buffer = vkh::BufferContext::createContext(engine.getCore(),
                                                   {.size = BYTES_PER_TILE * static_cast<size_t>(side * side),
                                                    .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                                    .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});

        // no tiles: no water anywhere
        upload({.words = {glm::uvec4(0), glm::uvec4(0)}});
    }

    DrainageBuffer::~DrainageBuffer() {
        if (pending.valid()) pending.wait();
        vkh::BufferContext::destroyContext(engine.getCore(), buffer);
    }

    bool DrainageBuffer::covers(const glm::vec2 xz, const uint32_t worldSeed) const {
        const glm::ivec2 away = glm::abs(glm::ivec2(glm::floor(xz / calc::WATER_TILE)) - centre);
        return filled && seed == worldSeed && std::max(away.x, away.y) < side / 2;
    }

    bool DrainageBuffer::follow(const glm::vec2 xz, const uint32_t worldSeed, const bool wait) {
        const glm::ivec2 tile = glm::ivec2(glm::floor(xz / calc::WATER_TILE));
        const auto request = [&] {
            pending = std::async(std::launch::async, assemble, tile, worldSeed, side, static_cast<size_t>(buffer.bufferSize));
        };
        const auto receive = [&] {
            const Contents contents = pending.get();
            if (contents.seed != worldSeed) return false;
            upload(contents);
            centre = contents.centre;
            seed = contents.seed;
            filled = true;
            return true;
        };
        bool changed = false;
        if (pending.valid() && pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready) changed = receive();
        const bool elsewhere = !filled || seed != worldSeed || centre != tile;
        if (!pending.valid() && elsewhere) request();
        if (wait && !covers(xz, worldSeed)) {
            // the one on its way may still belong to the place before a jump
            changed = receive() || changed;
            if (!covers(xz, worldSeed)) {
                request();
                changed = receive();
            }
        }
        return changed;
    }

    DrainageBuffer::Contents DrainageBuffer::assemble(const glm::ivec2 centre, const uint32_t seed, const int side, const size_t capacity) {
        std::vector<const calc::WaterTile *> tiles(static_cast<size_t>(side * side));
        const glm::ivec2 first = centre - side / 2;
        {
            std::atomic<int> next = 0;
            std::vector<std::jthread> threads;

            // the frames go on meanwhile
            for (unsigned i = 0; i < std::clamp(std::thread::hardware_concurrency() / 2, 1u, 6u); ++i) {
                threads.emplace_back([&] {
                    for (int k = next++; k < side * side; k = next++) tiles[k] = &calc::water_tile(first + glm::ivec2(k % side, k / side), seed);
                });
            }
        }

        // the places of the first bin, list entry, segment and lake; the tiles lie one behind the other in the lists
        const int binSide = side * calc::TILE_BINS;
        size_t listed = 0, segments = 0, lakes = 0;
        for (const calc::WaterTile *tile: tiles) {
            listed += tile->channelList.size() + tile->lakeList.size();
            segments += tile->segments.size();
            lakes += tile->lakes.size();
        }
        const size_t bins = 2, list = bins + static_cast<size_t>(binSide) * binSide, segment = list + (listed + 3) / 4, lake = segment + 4 * segments;
        Contents contents = {.centre = centre, .seed = seed};
        if ((lake + lakes) * sizeof(glm::uvec4) > capacity) {
            std::printf("[water] the net at %d, %d does not fit into its buffer\n", centre.x, centre.y);
            contents.words = {glm::uvec4(0), glm::uvec4(0)};
            return contents;
        }
        contents.words.resize(lake + lakes);
        contents.words[0] = {static_cast<uint32_t>(first.x), static_cast<uint32_t>(first.y), static_cast<uint32_t>(side), 0};
        contents.words[1] = {bins, list, segment, lake};
        auto *entries = reinterpret_cast<uint32_t *>(contents.words.data() + list);
        uint32_t entry = 0, firstSegment = 0, firstLake = 0;
        for (int k = 0; k < side * side; ++k) {
            const calc::WaterTile &tile = *tiles[k];
            const uint32_t channelStart = entry, lakeStart = entry + static_cast<uint32_t>(tile.channelList.size());
            for (const uint32_t number: tile.channelList) entries[entry++] = firstSegment + number;
            for (const uint32_t number: tile.lakeList) entries[entry++] = firstLake + number;
            for (int i = 0; i < calc::TILE_BINS * calc::TILE_BINS; ++i) {
                const calc::WaterTile::Bin &bin = tile.bins[i];
                const int x = k % side * calc::TILE_BINS + i % calc::TILE_BINS, z = k / side * calc::TILE_BINS + i / calc::TILE_BINS;
                contents.words[bins + static_cast<size_t>(z) * binSide + x] = {channelStart + bin.firstChannel, bin.channels, lakeStart + bin.firstLake, bin.lakes};
            }
            std::memcpy(contents.words.data() + segment + 4 * firstSegment, tile.segments.data(), tile.segments.size() * sizeof(calc::ChannelSegment));
            std::memcpy(contents.words.data() + lake + firstLake, tile.lakes.data(), tile.lakes.size() * sizeof(calc::Lake));
            firstSegment += static_cast<uint32_t>(tile.segments.size());
            firstLake += static_cast<uint32_t>(tile.lakes.size());
        }
        return contents;
    }

    void DrainageBuffer::upload(const Contents &contents) {
        vkh::Core &core = engine.getCore();
        const size_t size = contents.words.size() * sizeof(glm::uvec4);
        vkh::BufferContext staging = vkh::BufferContext::createContext(
                core, {.size = size,
                       .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                       .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT});
        vkh::BufferContext::mapMemory(core, staging);
        std::memcpy(staging.mappedMemory, contents.words.data(), size);
        {
            // the frames in flight still read the old net
            const vkh::ScopedNewCommandBufferExecutor executor(core, wc.getCommandPool());
            const VkCommandBuffer cbh = executor.getCommandBuffer().getCommandBufferHandle();
            {
                vkh::ScopedPipelineBarrierRecorder barrier(cbh);
                barrier.cmdMemoryBarrier(VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                         VK_PIPELINE_STAGE_TRANSFER_BIT);
            }
            vkh::BufferImageContextUtils::cmdCopyBuffer(executor.getCommandBuffer(), staging, buffer);
            vkh::ScopedPipelineBarrierRecorder barrier(cbh);
            barrier.cmdMemoryBarrier(VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                     VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        }
        vkh::BufferContext::destroyContext(core, staging);
    }
} // namespace merutilm::biome
