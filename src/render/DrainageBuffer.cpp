//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "DrainageBuffer.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <vulkan-helper/engine/executor/ScopedNewCommandBufferExecutor.hpp>
#include <vulkan-helper/engine/executor/ScopedPipelineBarrierRecorder.hpp>
#include <vulkan-helper/util/BufferImageContextUtils.hpp>
#include "terrain/Drainage.hpp"

namespace merutilm::biome {

    DrainageBuffer::DrainageBuffer(vkh::Engine &engine, vkh::WindowContext &wc, const int side) : engine(engine), wc(wc), side(side) {
        buffer = vkh::BufferContext::createContext(engine.getCore(),
                                                   {.size = BYTES_PER_TILE * static_cast<size_t>(side * side),
                                                    .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                                    .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                                    .sharedByQueues = true});

        // no tiles: no water anywhere
        upload(WaterNet::none());
    }

    DrainageBuffer::~DrainageBuffer() {
        if (pending.valid()) pending.wait();
        vkh::BufferContext::destroyContext(engine.getCore(), buffer);
    }

    bool DrainageBuffer::covers(const glm::vec2 xz, const uint32_t worldSeed) const {
        const glm::ivec2 away = glm::abs(glm::ivec2(glm::floor(xz / calc::WATER_TILE)) - centre);
        return filled && seed == worldSeed && std::max(away.x, away.y) < side / 2;
    }

    bool DrainageBuffer::holds(const glm::vec2 from, const glm::vec2 to, const uint32_t worldSeed) const {
        const glm::vec2 lowest = glm::vec2(centre - side / 2) * calc::WATER_TILE;
        const glm::vec2 highest = glm::vec2(centre + side / 2 + 1) * calc::WATER_TILE;
        return filled && seed == worldSeed && glm::all(glm::greaterThanEqual(from, lowest)) && glm::all(glm::lessThanEqual(to, highest));
    }

    bool DrainageBuffer::follow(const glm::vec2 xz, const uint32_t worldSeed, const bool wait) {
        const glm::ivec2 tile = glm::ivec2(glm::floor(xz / calc::WATER_TILE));
        const auto request = [&] {
            pending = std::async(std::launch::async, WaterNet::assemble, tile, worldSeed, side);
        };
        const auto receive = [&] {
            const WaterNet net = pending.get();
            if (net.seed != worldSeed) return false;
            const bool fits = net.words.size() * sizeof(glm::uvec4) <= buffer.bufferSize;
            if (!fits) std::printf("[water] the net at %d, %d does not fit into its buffer\n", net.centre.x, net.centre.y);
            upload(fits ? net : WaterNet::none());
            centre = net.centre;
            seed = net.seed;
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

    void DrainageBuffer::upload(const WaterNet &net) {
        vkh::Core &core = engine.getCore();
        const size_t size = net.words.size() * sizeof(glm::uvec4);
        vkh::BufferContext staging = vkh::BufferContext::createContext(
                core, {.size = size,
                       .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                       .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT});
        vkh::BufferContext::mapMemory(core, staging);
        std::memcpy(staging.mappedMemory, net.words.data(), size);
        {
            // the frames in flight still read the old net
            const std::lock_guard lock(mutex);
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
