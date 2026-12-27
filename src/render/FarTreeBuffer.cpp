//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "FarTreeBuffer.hpp"

#include <cstring>
#include <vulkan-helper/util/BufferImageContextUtils.hpp>
#include "vegetation/FarTrees.hpp"

namespace merutilm::biome {

    FarTreeBuffer::FarTreeBuffer(vkh::Engine &engine, vkh::WindowContext &wc) : core(engine.getCore()) {
        const FarTrees far = FarTrees::create();
        const size_t shapes = far.shapes.size() * sizeof(FarTrees::Shape), lots = far.lots.size() * sizeof(uint32_t);
        buffer = vkh::BufferContext::createContext(
                core, {.size = shapes + lots,
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                       .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT});
        vkh::BufferContext::mapMemory(core, buffer);
        auto *mapped = static_cast<std::byte *>(static_cast<void *>(buffer.mappedMemory));
        std::memcpy(mapped, far.shapes.data(), shapes);
        std::memcpy(mapped + shapes, far.lots.data(), lots);
        vkh::BufferImageContextUtils::localize(wc.getCommandPool(), buffer);
    }

    FarTreeBuffer::~FarTreeBuffer() { vkh::BufferContext::destroyContext(core, buffer); }
} // namespace merutilm::biome
