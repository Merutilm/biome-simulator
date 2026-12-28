//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <map>
#include <mutex>
#include <optional>
#include <vector>
#include "TerrainLayout.hpp"

namespace merutilm::biome {

    /** First-fit free list over triangle units with coalescing. */
    class PoolAllocator {
        std::map<uint32_t, uint32_t> freeRanges; // offset -> size
        uint32_t capacity;
        uint32_t used = 0;

    public:
        explicit PoolAllocator(const uint32_t capacity) : capacity(capacity) { freeRanges.emplace(0u, capacity); }

        std::optional<uint32_t> allocate(uint32_t size);

        void free(uint32_t offset, uint32_t size);

        void clear() {
            freeRanges.clear();
            freeRanges.emplace(0u, capacity);
            used = 0;
        }

        [[nodiscard]] uint32_t getUsed() const { return used; }

        [[nodiscard]] uint32_t getCapacity() const { return capacity; }
    };

    /** Where a chunk lies in the chunk table and in the pools. */
    struct ChunkRange {
        // chunk table slot, UINT32_MAX: no triangles
        uint32_t slot = UINT32_MAX;

        // triangles (index pool)
        uint32_t poolOffset = 0;
        uint32_t triangles = 0;

        // vertex pool; the uint16 indices are relative to it
        uint32_t vertexOffset = 0;
        uint32_t vertices = 0;
    };

    /** Places for the chunks. Thread-safe: the generator allocates while the streamer releases. */
    class ChunkPools {
        mutable std::mutex mutex = {};
        PoolAllocator trianglePool;
        PoolAllocator vertexPool;
        std::vector<uint32_t> freeSlots = {};

    public:
        ChunkPools(uint32_t triangleCapacity, uint32_t vertexCapacity);

        /** Nothing when one of the pools or the table is full. */
        [[nodiscard]] std::optional<ChunkRange> allocate(uint32_t vertices, uint32_t triangles);

        void release(const ChunkRange &range);

        void clear();

        /** Whether hardly any place is left. */
        [[nodiscard]] bool nearlyFull() const;

        [[nodiscard]] uint32_t getUsedTriangles() const;

        [[nodiscard]] uint32_t getUsedVertices() const;

        // the capacities never change
        [[nodiscard]] uint32_t getTriangleCapacity() const { return trianglePool.getCapacity(); }

        [[nodiscard]] uint32_t getVertexCapacity() const { return vertexPool.getCapacity(); }

    private:
        void fillSlots();
    };
} // namespace merutilm::biome
