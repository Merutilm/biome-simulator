//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "WispBuffer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include "terrain/TerrainLayout.hpp"

namespace merutilm::biome {

    namespace {
        // m/s: a calm wind blowing along WIND_DIRECTION (wind.glsl), and up because it is warm
        constexpr glm::vec3 DRIFT = {0.32f, 0.14f, 0.24f};
    } // namespace

    WispBuffer *WispBuffer::current = nullptr;

    WispBuffer::WispBuffer(vkh::Engine &engine) : core(engine.getCore()) {
        constexpr VkDeviceSize SIZE = sizeof(Wisp) * CAPACITY * LISTS;
        buffer = vkh::BufferContext::createContext(
                core, {.size = SIZE,
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                       .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT});
        vkh::BufferContext::mapMemory(core, buffer);
        std::memset(buffer.mappedMemory, 0, SIZE);
        current = this;
    }

    WispBuffer::~WispBuffer() {
        vkh::BufferContext::destroyContext(core, buffer);
        if (current == this) current = nullptr;
    }

    WispBuffer &WispBuffer::get() {
        if (current == nullptr) throw std::runtime_error("WispBuffer not created");
        return *current;
    }

    void WispBuffer::write(const std::vector<Herds::Puff> &puffs, const std::vector<Web> &webs, const glm::dvec3 &camera, const float dew, const float storm) {
        list = (list + 1) % LISTS;
        Wisp *out = static_cast<Wisp *>(static_cast<void *>(buffer.mappedMemory)) + static_cast<size_t>(list) * CAPACITY;
        count = 0;
        const auto add = [&](const glm::dvec3 &at, const int32_t kind, const float radius, const glm::vec4 &across, const glm::vec4 &up, const std::array<glm::vec4, 3> &ends) {
            const glm::dvec3 chunk = glm::floor(at / static_cast<double>(Constants::CHUNK_SIZE0));
            out[count++] = {.chunk = {glm::ivec3(chunk), kind},
                            .place = {glm::vec3(at - chunk * static_cast<double>(Constants::CHUNK_SIZE0)), radius},
                            .across = across,
                            .up = up,
                            .ends = ends};
        };
        const float reach = glm::mix(WEB_REACH, DEW_WEB_REACH, dew), torn = glm::smoothstep(0.42f, 0.55f, storm);
        for (const Web &web: webs) {
            const float away = static_cast<float>(glm::distance(web.at, camera));
            const float whole = (1.0f - glm::smoothstep(0.6f * reach, reach, away)) * (web.outside ? 1.0f - torn : 1.0f);
            if (whole <= 0.0f || count >= MAX_WEBS) continue;
            std::array<glm::vec4, 3> ends = {};
            if (web.ends) ends = {{{(*web.ends)[0], (*web.ends)[1]}, {(*web.ends)[2], (*web.ends)[3]}, {(*web.ends)[4], 0.0f, 1.0f}}};
            add(web.at, 1 + static_cast<int32_t>(std::lround(63.0f * (web.outside ? dew : 0.0f))), web.radius, {web.across, whole}, {web.up, web.dice}, ends);
        }
        for (size_t i = 0; i < puffs.size() && count < CAPACITY; ++i) {
            const Herds::Puff &puff = puffs[i];
            const float x = puff.age / Herds::PUFF_LIFE, left = 1.0f - x;

            // it spreads fast at first, then the air has nearly taken it up
            const float radius = puff.size * (0.35f + 1.85f * std::sqrt(x));
            const float opacity = 0.75f * left * std::sqrt(left) * puff.strength * (1.0f - 0.7f * storm) * glm::smoothstep(0.0f, 0.06f, x);

            // the air stops it, takes it along and lets it rise
            const float moved = (1.0f - std::exp(-3.0f * puff.age)) / 3.0f, carried = puff.age - moved;
            const glm::vec3 way = moved * puff.velocity + carried * DRIFT;
            add(puff.at + glm::dvec3(way), 0, radius, {0, 0, 0, opacity}, {0, 0, 0, puff.dice}, {});
        }
    }
} // namespace merutilm::biome
