//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "VolcanicSmoke.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <stdexcept>

namespace merutilm::biome {

    VolcanicSmoke *VolcanicSmoke::current = nullptr;

    VolcanicSmoke::VolcanicSmoke(vkh::Engine &engine) : core(engine.getCore()) {
        constexpr VkDeviceSize SIZE = sizeof(Header) + sizeof(SmokePlume) * MAX_PLUMES * LISTS;
        buffer = vkh::BufferContext::createContext(
                core, {.size = SIZE,
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                       .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT});
        vkh::BufferContext::mapMemory(core, buffer);
        std::memset(buffer.mappedMemory, 0, SIZE);
        current = this;
    }

    VolcanicSmoke::~VolcanicSmoke() {
        vkh::BufferContext::destroyContext(core, buffer);
        if (current == this) current = nullptr;
    }

    VolcanicSmoke &VolcanicSmoke::get() {
        if (current == nullptr) throw std::runtime_error("VolcanicSmoke not created");
        return *current;
    }

    void VolcanicSmoke::update(const uint32_t seed, const glm::vec2 camera) {
        constexpr float STEP = 1500.0f;
        if (pending.valid() && pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready) write(pending.get());
        if (!pending.valid() && (!searched || searchedSeed != seed || glm::distance(camera, searchedAt) >= STEP)) {
            searched = true;
            searchedSeed = seed;
            searchedAt = camera;
            pending = std::async(std::launch::async, allPlumesNear, seed, camera, DISTANCE, static_cast<size_t>(MAX_PLUMES));
        }
    }

    void VolcanicSmoke::write(const std::vector<SmokePlume> &plumes) {
        list = (list + 1) % LISTS;
        auto *header = static_cast<Header *>(static_cast<void *>(buffer.mappedMemory));
        std::ranges::copy(plumes, static_cast<SmokePlume *>(static_cast<void *>(header + 1)) + static_cast<size_t>(list) * MAX_PLUMES);
        *header = {.list = list, .count = static_cast<uint32_t>(plumes.size()), .unused = {}};
    }
} // namespace merutilm::biome
