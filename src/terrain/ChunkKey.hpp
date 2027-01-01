//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <cmath>
#include <cstdint>
#include <unordered_set>
#include "TerrainLayout.hpp"

namespace merutilm::biome {

    struct ChunkKey {
        glm::ivec3 coord; // chunk coordinate in units of its own level's chunk size
        int32_t level;
        /**
         * Where the next finer level's region (the hole, HOLE_CHUNKS^3 chunks) sits relative to this chunk, when the
         * chunk touches it (face, edge or corner): per axis, chunk coordinate - hole min in -1 .. HOLE_CHUNKS, stored
         * +1 in 3 bits; NO_HOLE otherwise. Part of the key: a chunk whose relation changes is a different mesh
         * (transition face, shrink taper, boundary cave weights).
         */
        uint32_t holeRelation;

        static constexpr uint32_t NO_HOLE = 0xFFFFFFFFu;

        bool operator==(const ChunkKey &) const = default;
    };

    struct ChunkKeyHasher {
        size_t operator()(const ChunkKey &k) const {
            size_t h = static_cast<size_t>(static_cast<uint32_t>(k.coord.x)) * 73856093u;
            h ^= static_cast<size_t>(static_cast<uint32_t>(k.coord.y)) * 19349663u;
            h ^= static_cast<size_t>(static_cast<uint32_t>(k.coord.z)) * 83492791u;
            h ^= static_cast<size_t>(k.level) * 2654435761u;
            h ^= static_cast<size_t>(k.holeRelation) * 0x9E3779B97F4A7C15ull;
            return h;
        }
    };

    /** Chunks that are still to come. Tells where the ones that they replace have to stay. */
    class MissingChunks {
        int32_t levels;

        // without hole relation: the chunks themselves, and every place that holds one of them
        std::unordered_set<ChunkKey, ChunkKeyHasher> places = {};
        std::unordered_set<ChunkKey, ChunkKeyHasher> holders = {};

        // level of the coarsest one, -1: none
        int32_t coarsest = -1;

    public:
        explicit MissingChunks(const int32_t levels) : levels(levels) {}

        void add(const ChunkKey &chunk);

        /** Is one of them still to come somewhere in the box of a chunk? */
        [[nodiscard]] bool overlap(const ChunkKey &chunk) const;
    };

    [[nodiscard]] inline int32_t floorDiv(const double v, const double unit) { return static_cast<int32_t>(std::floor(v / unit)); }

    /** One axis of ChunkKey::holeRelation: -1 .. HOLE_CHUNKS. */
    [[nodiscard]] int32_t holeRelationAxis(uint32_t relation, int32_t axis);

    /** Transition face | taper faces << 8 (ChunkPassParams::b.z) derived from a hole relation. */
    [[nodiscard]] uint32_t transitionCode(uint32_t holeRelation);
} // namespace merutilm::biome
