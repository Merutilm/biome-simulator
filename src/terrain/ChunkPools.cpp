//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "ChunkPools.hpp"

#include <iterator>

namespace merutilm::biome {

    std::optional<uint32_t> PoolAllocator::allocate(const uint32_t size) {
        for (auto it = freeRanges.begin(); it != freeRanges.end(); ++it) {
            if (it->second < size) {
                continue;
            }
            const uint32_t offset = it->first;
            const uint32_t rest = it->second - size;
            freeRanges.erase(it);
            if (rest > 0) {
                freeRanges.emplace(offset + size, rest);
            }
            used += size;
            return offset;
        }
        return std::nullopt;
    }

    void PoolAllocator::free(uint32_t offset, uint32_t size) {
        used -= size;
        auto next = freeRanges.lower_bound(offset);
        if (next != freeRanges.end() && offset + size == next->first) {
            size += next->second;
            next = freeRanges.erase(next);
        }
        if (next != freeRanges.begin()) {
            if (auto prev = std::prev(next); prev->first + prev->second == offset) {
                prev->second += size;
                return;
            }
        }
        freeRanges.emplace(offset, size);
    }

    ChunkPools::ChunkPools(const uint32_t triangleCapacity, const uint32_t vertexCapacity) :
        trianglePool(triangleCapacity), vertexPool(vertexCapacity) {
        fillSlots();
    }

    std::optional<ChunkRange> ChunkPools::allocate(const uint32_t vertices, const uint32_t triangles) {
        const std::lock_guard lock(mutex);
        if (freeSlots.empty()) return std::nullopt;
        const auto poolOffset = trianglePool.allocate(triangles);
        if (!poolOffset) return std::nullopt;
        const auto vertexOffset = vertexPool.allocate(vertices);
        if (!vertexOffset) {
            trianglePool.free(*poolOffset, triangles);
            return std::nullopt;
        }
        const uint32_t slot = freeSlots.back();
        freeSlots.pop_back();
        return ChunkRange{.slot = slot, .poolOffset = *poolOffset, .triangles = triangles, .vertexOffset = *vertexOffset, .vertices = vertices};
    }

    void ChunkPools::release(const ChunkRange &range) {
        const std::lock_guard lock(mutex);
        trianglePool.free(range.poolOffset, range.triangles);
        vertexPool.free(range.vertexOffset, range.vertices);
        freeSlots.push_back(range.slot);
    }

    void ChunkPools::clear() {
        const std::lock_guard lock(mutex);
        trianglePool.clear();
        vertexPool.clear();
        fillSlots();
    }

    bool ChunkPools::nearlyFull() const {
        constexpr double FULL = 0.85;
        const std::lock_guard lock(mutex);
        return trianglePool.getUsed() > FULL * trianglePool.getCapacity() || vertexPool.getUsed() > FULL * vertexPool.getCapacity() ||
               static_cast<double>(freeSlots.size()) < (1.0 - FULL) * Constants::MAX_CHUNK_SLOTS;
    }

    uint32_t ChunkPools::getUsedTriangles() const {
        const std::lock_guard lock(mutex);
        return trianglePool.getUsed();
    }

    uint32_t ChunkPools::getUsedVertices() const {
        const std::lock_guard lock(mutex);
        return vertexPool.getUsed();
    }

    void ChunkPools::fillSlots() {
        freeSlots.clear();
        freeSlots.reserve(Constants::MAX_CHUNK_SLOTS);
        for (uint32_t i = Constants::MAX_CHUNK_SLOTS; i-- > 0;) {
            freeSlots.push_back(i);
        }
    }
} // namespace merutilm::biome
