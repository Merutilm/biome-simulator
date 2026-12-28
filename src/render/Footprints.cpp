//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "Footprints.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace merutilm::biome {

    Footprints *Footprints::current = nullptr;

    Footprints::Footprints(vkh::Engine &engine) : core(engine.getCore()) {
        constexpr VkDeviceSize SIZE = sizeof(Header) + sizeof(Print) * CELLS * CELLS * SLOTS;
        buffer = vkh::BufferContext::createContext(
                core, {.size = SIZE,
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                       .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT});
        vkh::BufferContext::mapMemory(core, buffer);
        std::memset(buffer.mappedMemory, 0, SIZE);
        current = this;
    }

    Footprints::~Footprints() {
        vkh::BufferContext::destroyContext(core, buffer);
        if (current == this) current = nullptr;
    }

    Footprints &Footprints::get() {
        if (current == nullptr) throw std::runtime_error("Footprints not created");
        return *current;
    }

    void Footprints::add(const double x, const double z, const float yaw, const Kind kind, const float depth, const float time) {
        const double cellX = std::floor(x), cellZ = std::floor(z);
        const auto byte = [](const double share) { return static_cast<uint32_t>(std::clamp(share * 256.0, 0.0, 255.0)); };
        const double turn = static_cast<double>(yaw) / 6.283185307179586;
        const uint32_t deep = std::clamp(static_cast<uint32_t>(depth * 63.0f), 1u, 63u);
        const Print print = {.x = static_cast<int32_t>(cellX),
                             .z = static_cast<int32_t>(cellZ),
                             .form = byte(x - cellX) | byte(z - cellZ) << 8u | byte(turn - std::floor(turn)) << 16u |
                                     static_cast<uint32_t>(kind) << 24u | deep << 26u,
                             .time = time};
        const uint32_t cell = (static_cast<uint32_t>(print.z) & (CELLS - 1)) * CELLS + (static_cast<uint32_t>(print.x) & (CELLS - 1));
        auto *header = static_cast<Header *>(static_cast<void *>(buffer.mappedMemory));
        static_cast<Print *>(static_cast<void *>(header + 1))[cell * SLOTS + next[cell]] = print;
        next[cell] = static_cast<uint8_t>((next[cell] + 1u) % SLOTS);
        ++header->count;
    }
} // namespace merutilm::biome
