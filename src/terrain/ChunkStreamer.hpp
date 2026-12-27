//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <map>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vulkan-helper/engine/Engine.hpp>
#include "../vulkan/TerrainComputePipelines.hpp"
#include "TerrainAccel.hpp"

namespace merutilm::biome {

    struct ChunkKey {
        glm::ivec3 coord; // chunk coordinate in units of its own level's chunk size
        int level;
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

    struct ChunkValidation {
        uint64_t samples = 0;
        float maxAbsDiff = 0;
        uint64_t overTolerance = 0;
        uint64_t signFlipsNearZero = 0;
        uint64_t signFlipsFar = 0;

        // the fissure / pit / tube terms scale noise by up to ~117 (metres), so float noise differences of ~1e-5
        // show up as ~1e-3; the walls of the river valleys triple those of the land. 1e-2 density units = < 8 cm of
        // surface position. Sign flips far from 0 stay the hard test.
        static constexpr float TOLERANCE_ABS = 1e-2f;
        static constexpr float TOLERANCE_REL = 1e-4f;
        static constexpr float SIGN_EPSILON = 1e-3f;
        static constexpr uint32_t VALIDATED_BATCHES = 4;

        [[nodiscard]] bool passed() const { return samples > 0 && overTolerance == 0 && signFlipsFar == 0; }
    };

    struct StreamerStats {
        uint32_t levels = 0;
        uint32_t resident = 0;       // generated chunks, including empty ones
        uint32_t meshed = 0;         // chunks with triangles
        uint32_t queued = 0;
        uint32_t visible = 0;        // after frustum culling, last frame
        uint64_t triangles = 0;
        uint32_t poolUsed = 0;        // triangles (index pool)
        uint32_t poolCapacity = 0;
        uint32_t vertexPoolUsed = 0;  // shared vertices
        uint32_t vertexPoolCapacity = 0;
        uint64_t vertices = 0;
        uint64_t blasBytes = 0;
        uint64_t tlasBytes = 0;
        [[nodiscard]] double meshMiB() const {
            return (static_cast<double>(vertices) * sizeof(PackedVertex) + static_cast<double>(triangles) * 6.0) /
                   (1024.0 * 1024.0);
        }
        double lastBatchMs = 0;      // CPU wall time of the last batch (submit + wait)
        uint32_t lastBatchChunks = 0;
        ChunkValidation validation;
        uint64_t trianglesPerLevel[Constants::MAX_LEVELS] = {};
        uint32_t transitionChunks = 0;   // generated chunks with a transition face
        ChunkValidation faceValidation;  // transition face lattice vs CPU
        uint32_t meshedPerLevel[Constants::MAX_LEVELS] = {};
    };

    /**
     * Infinite terrain: LOD rings around the camera, each level 2x the voxel size of the previous one.
     * Level k spans 2*RING_HALF chunks per axis, minus the inner 4x4x4 hole covered by level k-1. Ring centres are
     * snapped to the coarser grid so the hole is always made of whole level-k chunks.
     *
     * Generation (per batch of up to BATCH_CHUNKS): density (+ transition face) -> count -> CPU pool allocation ->
     * extract (regular + transition cells). Level-k chunks sharing a face with the hole carry Transvoxel transition
     * cells on that face, so the levels meet without cracks.
     * Not yet: async compute, deferred frees.
     */
    class ChunkStreamer {
        struct Chunk {
            uint32_t slot = UINT32_MAX;  // chunk table slot, UINT32_MAX when empty
            uint32_t poolOffset = 0;     // triangles (index pool)
            uint32_t triangles = 0;
            uint32_t vertexOffset = 0;   // vertex pool; uint16 indices are relative to it
            uint32_t vertices = 0;
            vkh::AccelerationStructureContext blas = {}; // compacted, shadows / ray queries
        };

        /** Heights a chunk column has to cover (m). */
        struct ColumnRange {
            // of the ground
            float lowest = 0;
            float highest = 0;

            // of the deepest cenote pit; the default changes nothing
            float pitBottom = 1e9f;
        };

        struct VisibleDraw {
            float distance2 = 0; // squared distance camera - chunk box (m^2)
            VkDrawIndexedIndirectCommand command = {};
        };

        vkh::Engine &engine;
        vkh::WindowContext &wc;
        std::vector<std::unique_ptr<vkh::PipelineConfigurator>> computeConfigurators = {};
        const vkh::BufferContext &waterNet;
        CPCChunkDensity *densityPass = nullptr;
        CPCChunkExtract *extractPass = nullptr;

        vkh::BufferContext scratchBuffer = {};
        vkh::BufferContext vertexBuffer = {};  // PackedVertex pool
        vkh::BufferContext indexBuffer = {};   // uint16 index pool (3 per triangle)
        vkh::BufferContext edgeBuffer = {};    // per batch slot: lattice edge -> local vertex
        vkh::BufferContext countBuffer = {};   // per batch slot: vertices, triangles
        vkh::BufferContext cellTableBuffer = {}; // TransvoxelTables
        vkh::BufferContext tableBuffer = {};   // host visible, ChunkEntry[MAX_CHUNK_SLOTS]
        vkh::BufferContext drawBuffer = {};    // host visible, VkDrawIndexedIndirectCommand[MAX_FRAMES_IN_FLIGHT][MAX_CHUNK_SLOTS]

        std::unique_ptr<TerrainAccel> accel = nullptr;
        PoolAllocator pool;        // triangles
        PoolAllocator vertexPool;  // vertices
        std::vector<uint32_t> freeSlots = {};
        std::unordered_map<ChunkKey, Chunk, ChunkKeyHasher> resident = {};
        std::unordered_set<ChunkKey, ChunkKeyHasher> desired = {};
        std::vector<ChunkKey> queue = {};      // sorted, highest priority at the back
        std::vector<ChunkKey> deferred = {};   // found no space in the pools: tried again once chunks were released
        std::unordered_map<uint64_t, ColumnRange> columnRanges = {}; // (level, cx, cz)

        // columns (cx, cz, level) around the rings, the next at the back: computed before the rings reach them
        std::vector<glm::ivec3> columnsAhead = {};

        uint32_t seed = Constants::WORLD_SEED;
        int levels = 5;
        glm::ivec3 lastCameraChunk = glm::ivec3(INT32_MIN);
        bool dirty = true;

        // the camera is in the caves: with the ring of CAVE_LEVEL
        bool fineCaves = false;
        uint32_t validatedBatches = 0;
        StreamerStats stats = {};
        std::vector<VisibleDraw> visibleDraws = {}; // writeDraws scratch, kept for its capacity

        /** Each pool is bound as one SSBO, so it may not exceed maxStorageBufferRange (spec minimum 128 MiB). */
        static uint32_t poolTriangleCapacity(vkh::Core &core);

        static constexpr double COLUMNS_MS = 0.7;

        // chunks of the next batch, follows the time of the last one: up to BATCH_CHUNKS
        double batchSize = 4.0;

        static uint32_t poolVertexCapacity(vkh::Core &core);

    public:
        /** waterNet: DrainageBuffer, owned by the renderer */
        ChunkStreamer(vkh::Engine &engine, vkh::WindowContext &wc, const vkh::BufferContext &waterNet);

        ~ChunkStreamer();

        ChunkStreamer(const ChunkStreamer &) = delete;

        ChunkStreamer &operator=(const ChunkStreamer &) = delete;

        ChunkStreamer(ChunkStreamer &&) = delete;

        ChunkStreamer &operator=(ChunkStreamer &&) = delete;

        /** Drops every chunk (waits for the device) and switches the seed. */
        void reset(uint32_t newSeed);

        void setLevels(int newLevels);

        /** Recomputes the desired set when the camera crosses a LOD-0 chunk, then generates one batch of about batchBudgetMs. */
        void update(const glm::dvec3 &camera, double batchBudgetMs);

        [[nodiscard]] bool idle() const { return queue.empty(); }

        /**
         * Writes one TLAS instance per meshed resident chunk (no culling: shadows come from off-screen too),
         * translated relative to the camera's LOD-0 chunk. Returns the instance count.
         */
        uint32_t writeInstances(uint32_t frameIndex, const glm::ivec3 &cameraChunk0) const;

        [[nodiscard]] TerrainAccel &getAccel() const { return *accel; }

        /** Frustum-culls resident chunks and writes this frame's indirect commands, near to far. Returns the draw count. */
        uint32_t writeDraws(uint32_t frameIndex, const glm::mat4 &viewProjRelative, const glm::dvec3 &camera);

        [[nodiscard]] static VkDeviceSize drawOffset(const uint32_t frameIndex) {
            return static_cast<VkDeviceSize>(frameIndex) * Constants::MAX_CHUNK_SLOTS * sizeof(VkDrawIndexedIndirectCommand);
        }

        [[nodiscard]] const vkh::BufferContext &getVertexBuffer() const { return vertexBuffer; }

        [[nodiscard]] const vkh::BufferContext &getIndexBuffer() const { return indexBuffer; }

        [[nodiscard]] const vkh::BufferContext &getTableBuffer() const { return tableBuffer; }

        [[nodiscard]] const vkh::BufferContext &getWaterNet() const { return waterNet; }

        [[nodiscard]] const vkh::BufferContext &getDrawBuffer() const { return drawBuffer; }

        [[nodiscard]] const StreamerStats &getStats() const { return stats; }

        struct ResidentChunk {
            glm::ivec3 coord;    // in the level's chunk units
            uint32_t slot;       // chunk table slot
            uint32_t triangles;
            bool hasBlas;
        };

        /** Meshed chunks of one level (grass generation walks level 0, which has a hole around a camera in the caves). */
        [[nodiscard]] std::vector<ResidentChunk> residentChunks(int level) const;

        [[nodiscard]] uint32_t getSeed() const { return seed; }

        /** Levels needed so the outermost ring reaches the view distance. */
        static int levelsForViewDistance(double viewDistance);

    private:
        void rebuildDesired(const glm::dvec3 &camera);

        /** Fills columnsAhead with what the rings lack for the camera's next steps. */
        void planColumns(const glm::dvec3 &camera);

        /** Computes columns of columnsAhead for about COLUMNS_MS. */
        void prepareColumns();

        [[nodiscard]] int finestLevel() const { return fineCaves ? Constants::CAVE_LEVEL : 0; }

        /** Is the camera well below all of the ground around it? A little deeper to become true than to stay it. */
        [[nodiscard]] bool inCaves(const glm::dvec3 &camera);

        void processBatch(double budgetMs);

        /** Frees the chunks that are no longer desired; true when there were any. */
        bool releaseUndesired();

        void validateSlot0(const ChunkPassParams &params);

        void validateFace(uint32_t batchSlot, const ChunkPassParams &params);

    public:
        /** Transition face | taper faces << 8 (ChunkPassParams::b.z) derived from a hole relation. */
        static uint32_t transitionCode(uint32_t holeRelation);

        /**
         * Debug: reads back every resident triangle and counts edges used by exactly one triangle (cracks), split into
         * edges on a LOD boundary plane and others. Waits for the device; slow.
         */
        struct CrackReport {
            uint64_t triangles = 0;
            uint64_t degenerate = 0;
            uint64_t openOnLodBoundary = 0;
            uint64_t openElsewhere = 0;
            uint64_t badIndices = 0;      // index >= the chunk's vertex count (must be 0)
        };

        CrackReport checkCracks(const glm::dvec3 &camera);

    private:

        [[nodiscard]] ColumnRange columnRange(int level, int cx, int cz);
    };
} // namespace merutilm::biome
