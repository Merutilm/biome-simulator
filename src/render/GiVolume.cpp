//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "GiVolume.hpp"

#include <cmath>
#include <cstdint>
#include <stdexcept>

#include <vulkan-helper/engine/executor/ScopedNewCommandBufferExecutor.hpp>

namespace merutilm::biome {

    GiVolume *GiVolume::current = nullptr;

    GiVolume::GiVolume(vkh::Engine &engine, vkh::WindowContext &wc) : core(engine.getCore()) {
        const VkDeviceSize size = HEADER_BYTES + static_cast<VkDeviceSize>(PROBES) * PROBE_BYTES;
        buffer = vkh::BufferContext::createContext(
                core, {.size = size,
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                       .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});
        {
            const vkh::ScopedNewCommandBufferExecutor executor(core, wc.getCommandPool());
            vkCmdFillBuffer(executor.getCommandBuffer().getCommandBufferHandle(), buffer.buffer, 0, VK_WHOLE_SIZE, 0);
        }
        warmup = 8;
        current = this;
    }

    GiVolume::~GiVolume() {
        vkh::BufferContext::destroyContext(core, buffer);
        if (current == this) current = nullptr;
    }

    GiVolume &GiVolume::get() {
        if (current == nullptr) throw std::runtime_error("GiVolume not created");
        return *current;
    }

    uint32_t GiVolume::cmdBeginFrame(const VkCommandBuffer cbh, const glm::ivec3 cameraChunk, const glm::vec3 cameraFrac,
                                     const glm::vec3 sunDir) {
        constexpr uint32_t NORMAL_UPDATE = PROBES / 8;
        constexpr float SHORT_AVERAGE = 4.0f, LONG_AVERAGE = 32.0f; // updates per probe
        const uint32_t perUpdate = warmup > 0 ? PROBES : NORMAL_UPDATE;
        const glm::vec3 sun = glm::normalize(sunDir);
        settledSun = counter == 0 ? sun : glm::normalize(glm::mix(settledSun, sun, 1.0f / 64.0f));
        const bool sunSettled = glm::dot(settledSun, sun) > std::cos(glm::radians(3.0f));
        Header header{};
        const glm::ivec3 dims(DX, DY, DZ);
        for (int32_t c = 0; c < CASCADES; ++c) {
            const int32_t s = SPACING[c];
            const glm::ivec3 cam = cameraChunk * (64 / s) +
                                   glm::ivec3(glm::floor(cameraFrac / static_cast<float>(s)));
            header.origin[c] = glm::ivec4(cam - dims / 2, s);
        }
        // the first update is a full one (warmup): lookups are enabled from the next frame on
        header.params = glm::vec4(counter > 0 ? 1.0f : 0.0f, static_cast<float>(counter),
                                  static_cast<float>(perUpdate), warmup == 0 && sunSettled ? LONG_AVERAGE : SHORT_AVERAGE);
        // earlier frames' shader reads (fragment / compute) before the header write
        VkMemoryBarrier before = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                                  .pNext = nullptr,
                                  .srcAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT,
                                  .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT};
        vkCmdPipelineBarrier(cbh, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &before, 0, nullptr, 0, nullptr);
        vkCmdUpdateBuffer(cbh, buffer.buffer, 0, sizeof(Header), &header);
        VkMemoryBarrier after = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                                 .pNext = nullptr,
                                 .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                                 .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT};
        vkCmdPipelineBarrier(cbh, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 1, &after, 0,
                             nullptr, 0, nullptr);
        if (warmup > 0) --warmup;
        ++counter;
        return perUpdate;
    }
} // namespace merutilm::biome
