//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "AnimalBuffer.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include "terrain/TerrainLayout.hpp"

namespace merutilm::biome {

    AnimalBuffer *AnimalBuffer::current = nullptr;

    AnimalBuffer::AnimalBuffer(vkh::Engine &engine) : core(engine.getCore()) {
        const auto mapped = [this](const VkDeviceSize size) {
            vkh::BufferContext buffer = vkh::BufferContext::createContext(
                    core, {.size = size,
                           .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                           .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT});
            vkh::BufferContext::mapMemory(core, buffer);
            std::memset(buffer.mappedMemory, 0, size);
            return buffer;
        };
        const AnimalMeshes meshes;
        ranges = meshes.getRanges();
        const size_t size = meshes.getVertices().size() * sizeof(AnimalVertex);
        vertices = mapped(size);
        std::memcpy(vertices.mappedMemory, meshes.getVertices().data(), size);
        instances = mapped(sizeof(Header) + sizeof(Instance) * CAPACITY * LISTS);
        current = this;
    }

    AnimalBuffer::~AnimalBuffer() {
        vkh::BufferContext::destroyContext(core, instances);
        vkh::BufferContext::destroyContext(core, vertices);
        if (current == this) current = nullptr;
    }

    AnimalBuffer &AnimalBuffer::get() {
        if (current == nullptr) throw std::runtime_error("AnimalBuffer not created");
        return *current;
    }

    void AnimalBuffer::write(const std::vector<Animal> &animals, const glm::dvec3 &camera) {
        // m, beyond it the shadow of a deer is not worth a look
        constexpr double SHADE_REACH = 110.0;
        list = (list + 1) % LISTS;
        std::vector<Animal> sorted = animals;
        const auto deer = std::ranges::find_if(sorted, [](const Animal &animal) { return animal.kind != AnimalKind::DEER; });
        const auto away = [&](const Animal &animal) { return glm::distance(animal.at, camera); };
        std::sort(sorted.begin(), deer, [&](const Animal &a, const Animal &b) { return away(a) < away(b); });
        const auto near = std::find_if(sorted.begin(), deer, [&](const Animal &animal) { return away(animal) > SHADE_REACH; });

        auto *header = static_cast<Header *>(static_cast<void *>(instances.mappedMemory));
        Instance *out = static_cast<Instance *>(static_cast<void *>(header + 1)) + static_cast<size_t>(list) * CAPACITY;
        for (Draw &draw: draws) draw.count = 0;
        const auto total = static_cast<uint32_t>(std::min<size_t>(sorted.size(), CAPACITY));
        for (uint32_t i = 0; i < total; ++i) {
            const Animal &animal = sorted[i];
            const auto kind = static_cast<uint32_t>(animal.kind);
            const glm::dvec3 chunk = glm::floor(animal.at / static_cast<double>(Constants::CHUNK_SIZE0));
            out[i] = {.chunk = {glm::ivec3(chunk), static_cast<int>(kind + (animal.stag ? 16u : 0u))},
                      .place = {glm::vec3(animal.at - chunk * static_cast<double>(Constants::CHUNK_SIZE0)), animal.scale},
                      .velocity = {animal.velocity, animal.phase},
                      .pose = {animal.yaw, animal.pitch, animal.roll, animal.effort},
                      .colour = {animal.colour, animal.head}};
            Draw &draw = draws[kind];
            if (draw.count == 0) draw = {.vertices = ranges[kind], .first = list * CAPACITY + i, .count = 0};
            ++draw.count;
        }
        const auto shading = static_cast<uint32_t>(std::min<ptrdiff_t>(near - sorted.begin(), SHADED));
        *header = {.list = list, .shading = shading, .unused = {}};
    }
} // namespace merutilm::biome
