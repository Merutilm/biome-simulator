//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "DrainageBuffer.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vulkan-helper/engine/executor/ScopedNewCommandBufferExecutor.hpp>
#include <vulkan-helper/engine/executor/ScopedPipelineBarrierRecorder.hpp>
#include <vulkan-helper/util/Constants.hpp>
#include "terrain/Drainage.hpp"

namespace merutilm::biome {

    DrainageBuffer::DrainageBuffer(vkh::Engine &engine, vkh::WindowContext &wc, const int32_t side, const bool byFrames) :
        engine(engine), wc(wc), side(side), byFrames(byFrames) {
        buffer = vkh::BufferContext::createContext(engine.getCore(),
                                                   {.size = BYTES_PER_TILE * static_cast<size_t>(side * side),
                                                    .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                                    .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                                    .sharedByQueues = true});

        // no tiles: no water anywhere
        Staged none = stage(WaterNet::none());
        upload(none);
    }

    DrainageBuffer::~DrainageBuffer() {
        if (pending.valid()) vkh::BufferContext::destroyContext(engine.getCore(), pending.get().staging);
        if (next) vkh::BufferContext::destroyContext(engine.getCore(), next->staging);
        for (auto &[staging, frames]: copied) {
            vkh::BufferContext::destroyContext(engine.getCore(), staging);
        }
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
            pending = std::async(std::launch::async, [this, tile, worldSeed] { return stage(WaterNet::assemble(tile, worldSeed, side)); });
        };
        const auto receive = [&] {
            Staged net = pending.get();
            if (net.seed != worldSeed) {
                vkh::BufferContext::destroyContext(engine.getCore(), net.staging);
                return false;
            }
            if (byFrames) {
                // one that no frame has copied is out of date
                if (next) vkh::BufferContext::destroyContext(engine.getCore(), next->staging);
                next = net;
            } else {
                upload(net);
            }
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

    DrainageBuffer::Staged DrainageBuffer::stage(const WaterNet &net) const {
        const size_t size = net.words.size() * sizeof(glm::uvec4);
        if (size > buffer.bufferSize) {
            std::printf("[water] the net at %d, %d does not fit into its buffer\n", net.centre.x, net.centre.y);
            WaterNet none = WaterNet::none();
            none.centre = net.centre;
            none.seed = net.seed;
            return stage(none);
        }
        vkh::Core &core = engine.getCore();
        Staged staged = {.centre = net.centre, .seed = net.seed, .staging = vkh::BufferContext::createContext(
                core, {.size = size,
                       .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                       .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT})};
        vkh::BufferContext::mapMemory(core, staged.staging);
        std::memcpy(staged.staging.mappedMemory, net.words.data(), size);
        return staged;
    }

    void DrainageBuffer::upload(Staged &net) {
        vkh::Core &core = engine.getCore();
        {
            // the frames in flight still read the old net
            const std::lock_guard lock(mutex);
            const vkh::ScopedNewCommandBufferExecutor executor(core, wc.getCommandPool());
            cmdCopy(executor.getCommandBuffer().getCommandBufferHandle(), net);
        }
        vkh::BufferContext::destroyContext(core, net.staging);
    }

    void DrainageBuffer::cmdUpload(const VkCommandBuffer cbh) {
        for (auto &[staging, frames]: copied) {
            if (++frames > vkh::Constants::MAX_FRAMES_IN_FLIGHT) vkh::BufferContext::destroyContext(engine.getCore(), staging);
        }
        std::erase_if(copied, [](const auto &c) { return c.second > vkh::Constants::MAX_FRAMES_IN_FLIGHT; });
        if (!next) return;
        cmdCopy(cbh, *next);
        copied.emplace_back(next->staging, 0);
        next.reset();
    }

    void DrainageBuffer::cmdCopy(const VkCommandBuffer cbh, const Staged &net) const {
        {
            vkh::ScopedPipelineBarrierRecorder barrier(cbh);
            barrier.cmdMemoryBarrier(VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                     VK_PIPELINE_STAGE_TRANSFER_BIT);
        }
        const VkBufferCopy region = {.srcOffset = 0, .dstOffset = 0, .size = net.staging.bufferSize};
        vkCmdCopyBuffer(cbh, net.staging.buffer, buffer.buffer, 1, &region);
        vkh::ScopedPipelineBarrierRecorder barrier(cbh);
        barrier.cmdMemoryBarrier(VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
    }
} // namespace merutilm::biome
