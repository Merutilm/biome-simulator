//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>
#include "ChunkKey.hpp"

namespace merutilm::biome {

    /** The chunks around a camera, and what they were chosen by. */
    struct RingPlan {
        uint32_t seed = 0;
        int32_t levels = 0;

        // LOD-0 chunk of the camera
        glm::ivec3 cameraChunk = glm::ivec3(INT32_MIN);

        // CAVE_LEVEL for a camera in the caves, above 0 for a fast one
        int32_t finestLevel = 0;

        // the most urgent ones at the back
        std::vector<ChunkKey> chunks = {};

        // the box of the outermost ring (m)
        glm::dvec3 lowest = glm::dvec3(0.0);
        glm::dvec3 highest = glm::dvec3(0.0);
    };

    /**
     * Chooses the chunks of the LOD rings around the camera. Level k spans 2*RING_HALF chunks per axis, minus the inner
     * 4x4x4 hole covered by level k-1. Ring centres are snapped to the coarser grid so the hole is always made of whole
     * level-k chunks. No Vulkan and no locks: one thread at a time (ChunkStreamer runs it in the background).
     */
    class RingPlanner {
        /** Heights a chunk column has to cover (m). */
        struct ColumnRange {
            // of the ground
            float lowest = 0;
            float highest = 0;

            // of the deepest cenote pit; the default changes nothing
            float pitBottom = 1e9f;
        };

        static constexpr double COLUMNS_MS = 4.0;

        // more columns than this are forgotten: a long flight
        static constexpr size_t MAX_COLUMNS = 100000;

        uint32_t seed = Constants::WORLD_SEED;

        // (level, cx, cz)
        std::unordered_map<uint64_t, ColumnRange> columnRanges = {};

        // columns (cx, cz, level) around the rings, the next at the back: computed before the rings reach them
        std::vector<glm::ivec3> columnsAhead = {};

        // of the last plan, without its chunks
        RingPlan last = {};

    public:
        /**
         * The chunks for a camera; nothing when they are still the same as for the last call, then it computes some columns
         * ahead instead. fastestLevel: the finest level that keeps up with the speed of the camera.
         */
        [[nodiscard]] std::optional<RingPlan> plan(const glm::dvec3 &camera, uint32_t newSeed, int32_t levels, int32_t fastestLevel);

        /** Whether another call for the same camera would still compute something. */
        [[nodiscard]] bool busy() const { return !columnsAhead.empty(); }

        /** The next call plans anew. */
        void forget() { last = {}; }

    private:
        /** Is the camera well below all of the ground around it? A little deeper to become true than to stay it. */
        [[nodiscard]] bool inCaves(const glm::dvec3 &camera);

        [[nodiscard]] RingPlan chunksAround(const glm::dvec3 &camera);

        /** Fills columnsAhead with what the rings lack for the camera's next steps. */
        void planColumns(const glm::dvec3 &camera);

        /** Computes columns of columnsAhead for about COLUMNS_MS. */
        void prepareColumns();

        [[nodiscard]] ColumnRange columnRange(int32_t level, int32_t cx, int32_t cz);
    };
} // namespace merutilm::biome
