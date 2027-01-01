//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "AnimalBuffer.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include "terrain/TerrainLayout.hpp"

namespace merutilm::biome {

    AnimalBuffer *AnimalBuffer::current = nullptr;

    AnimalBuffer::AnimalBuffer(vkh::Engine &engine) : core(engine.getCore()), instances(core, CAPACITY, sizeof(Header)) {
        const AnimalMeshes meshes;
        ranges = meshes.getRanges();
        const size_t size = meshes.getVertices().size() * sizeof(AnimalVertex);
        vertices = vkh::BufferContext::createMappedContext(core, size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        std::memcpy(vertices.mappedMemory, meshes.getVertices().data(), size);
        current = this;
    }

    AnimalBuffer::~AnimalBuffer() {
        vkh::BufferContext::destroyContext(core, vertices);
        if (current == this) current = nullptr;
    }

    AnimalBuffer &AnimalBuffer::get() {
        if (current == nullptr) throw std::runtime_error("AnimalBuffer not created");
        return *current;
    }

    void AnimalBuffer::write(const std::vector<Animal> &animals) {
        const std::span<Instance> out = instances.next();
        for (Draw &draw: draws) draw.count = 0;
        const auto total = static_cast<uint32_t>(std::min<size_t>(animals.size(), CAPACITY));
        for (uint32_t i = 0; i < total; ++i) {
            const Animal &animal = animals[i];
            const auto kind = static_cast<uint32_t>(animal.kind);
            const glm::dvec3 chunk = glm::floor(animal.at / static_cast<double>(Constants::CHUNK_SIZE0));
            out[i] = {.chunk = {glm::ivec3(chunk), static_cast<int32_t>(kind)},
                      .place = {glm::vec3(animal.at - chunk * static_cast<double>(Constants::CHUNK_SIZE0)), animal.scale},
                      .velocity = {animal.velocity, animal.phase},
                      .pose = {animal.yaw, animal.pitch, animal.roll, animal.effort},
                      .colour = {animal.colour, 2.0f * static_cast<float>(animal.pattern) + animal.folded}};
            Draw &draw = draws[kind];
            if (draw.count == 0) draw = {.vertices = ranges[kind], .first = instances.getFirst() + i, .count = 0};
            ++draw.count;
        }
        instances.header<Header>() = {.list = instances.getList(), .unused = {}};
    }
} // namespace merutilm::biome
