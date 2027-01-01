//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <chrono>
#include <cstdint>
#include <future>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vulkan-helper/engine/Engine.hpp>
#include "ChunkGenerator.hpp"
#include "RingPlanner.hpp"
#include "TerrainAccel.hpp"

namespace merutilm::biome {

    struct StreamerStats {
        uint32_t levels = 0;
        uint32_t resident = 0;       // generated chunks, including empty ones
        uint32_t meshed = 0;         // chunks with triangles
        uint32_t queued = 0;

        // of the camera (m/s), smoothed
        double speed = 0;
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
        // from the start of the last batch to its end, in the background
        double lastBatchMs = 0;
        uint32_t lastBatchChunks = 0;
        ChunkValidation validation;
        uint64_t trianglesPerLevel[Constants::MAX_LEVELS] = {};
        uint32_t transitionChunks = 0;   // generated chunks with a transition face
        ChunkValidation faceValidation;  // transition face lattice vs CPU
        uint32_t meshedPerLevel[Constants::MAX_LEVELS] = {};
    };

    /**
     * Infinite terrain: LOD rings around the camera, each level 2x the voxel size of the previous one (RingPlanner).
     *
     * The planning and the generation of the meshes (ChunkGenerator) run in the background, the frames only take over what
     * is finished. Chunks that are no longer needed are freed once no frame in flight can draw them any more.
     */
    class ChunkStreamer {
        /** A chunk that is no longer drawn. */
        struct Retired {
            Chunk chunk;

            // drawnFrames when it was drawn for the last time
            uint64_t lastFrame;
        };

        struct VisibleDraw {
            float distance2 = 0; // squared distance camera - chunk box (m^2)
            VkDrawIndexedIndirectCommand command = {};
        };

        vkh::Engine &engine;
        vkh::WindowContext &wc;
        DrainageBuffer &waterNet;

        vkh::BufferContext vertexBuffer = {};  // PackedVertex pool
        vkh::BufferContext indexBuffer = {};   // uint16 index pool (3 per triangle)
        vkh::BufferContext tableBuffer = {};   // host visible, ChunkEntry[MAX_CHUNK_SLOTS]
        vkh::BufferContext drawBuffer = {};    // host visible, VkDrawIndexedIndirectCommand[MAX_FRAMES_IN_FLIGHT][MAX_CHUNK_SLOTS]

        std::unique_ptr<TerrainAccel> accel = nullptr;
        ChunkPools pools;
        std::unique_ptr<ChunkGenerator> generator = nullptr;
        RingPlanner planner = {};

        // of the generator and of the planner: at most one call at a time
        std::future<GeneratedBatch> batch = {};
        std::future<std::optional<RingPlan>> nextPlan = {};

        // its chunks are in desired and queue
        RingPlan plan = {};

        std::unordered_map<ChunkKey, Chunk, ChunkKeyHasher> resident = {};
        std::unordered_set<ChunkKey, ChunkKeyHasher> desired = {};

        // highest priority at the back; those of the plan that were not resident when it arrived
        std::vector<ChunkKey> queue = {};

        // found no space in the pools: tried again once chunks were released
        std::vector<ChunkKey> deferred = {};
        std::vector<Retired> retired = {};

        // counts writeDraws
        uint64_t drawnFrames = 0;

        // there may be resident chunks that are not desired
        bool stale = false;

        // resident, not desired, and everything that replaces them is there
        std::unordered_set<ChunkKey, ChunkKeyHasher> sunk = {};

        uint32_t seed = Constants::WORLD_SEED;
        int32_t levels = 5;

        // of the last update; the planner has not seen its position yet while moved
        glm::dvec3 lastCamera = {};
        std::chrono::steady_clock::time_point lastUpdate = {};
        bool moved = true;

        // m/s, smoothed
        double speed = 0;

        // the finest level for this speed
        int32_t fastestLevel = 0;
        StreamerStats stats = {};
        std::vector<VisibleDraw> visibleDraws = {}; // writeDraws scratch, kept for its capacity

        /** Each pool is bound as one SSBO, so it may not exceed maxStorageBufferRange (spec minimum 128 MiB). */
        static uint32_t poolTriangleCapacity(vkh::Core &core);

        // m/s up to which the finest level keeps up with the camera; every coarser level twice as much
        static constexpr double LEVEL_SPEED = 150.0;

        // chunks of the next batch, follows the time of the last one: up to BATCH_CHUNKS
        double batchSize = 4.0;

        static uint32_t poolVertexCapacity(vkh::Core &core);

    public:
        /** waterNet: owned by the renderer */
        ChunkStreamer(vkh::Engine &engine, vkh::WindowContext &wc, DrainageBuffer &waterNet);

        ~ChunkStreamer();

        ChunkStreamer(const ChunkStreamer &) = delete;

        ChunkStreamer &operator=(const ChunkStreamer &) = delete;

        ChunkStreamer(ChunkStreamer &&) = delete;

        ChunkStreamer &operator=(ChunkStreamer &&) = delete;

        /** Drops every chunk (waits for the background work and the device) and switches the seed. */
        void reset(uint32_t newSeed);

        void setLevels(const int32_t newLevels) { levels = newLevels; }

        /**
         * Takes over finished plans and batches and starts the next ones; a batch is meant to take about batchBudgetMs.
         * wait: until both are finished (loading), otherwise it never waits.
         */
        void update(const glm::dvec3 &camera, double batchBudgetMs, bool wait);

        /** Whether every chunk around the camera of the last update is there. */
        [[nodiscard]] bool idle() const;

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

        [[nodiscard]] const vkh::BufferContext &getWaterNet() const { return waterNet.getBuffer(); }

        [[nodiscard]] const vkh::BufferContext &getDrawBuffer() const { return drawBuffer; }

        [[nodiscard]] const StreamerStats &getStats() const { return stats; }

        struct ResidentChunk {
            glm::ivec3 coord;    // in the level's chunk units
            uint32_t slot;       // chunk table slot
            uint32_t triangles;
            bool hasBlas;

            // it stays, and the chunks above it are there, too: a ray finds out what lies under the open sky
            bool roofKnown;
        };

        // as far up as grass_generate.comp looks for a roof (150 m)
        static constexpr int32_t ROOF_CHUNKS = 3;

        /** Meshed chunks of one level (grass generation walks level 0, which has a hole around a camera in the caves). */
        [[nodiscard]] std::vector<ResidentChunk> residentChunks(int32_t level) const;

        [[nodiscard]] uint32_t getSeed() const { return seed; }

        /** Levels needed so the outermost ring reaches the view distance. */
        static int32_t levelsForViewDistance(double viewDistance);

    private:
        /** Whether the chunks of plan are those around the camera of the last update. */
        [[nodiscard]] bool planned() const;

        /** Follows the speed of the camera (speed, fastestLevel). */
        void measureSpeed(const glm::dvec3 &camera);

        /** Takes over a finished plan, and starts the next one. */
        void updatePlan(const glm::dvec3 &camera, bool wait);

        /** Takes over a finished batch, and starts the next one. */
        void updateBatch(double budgetMs, bool wait);

        /** Makes the chunks of a batch resident. */
        void install(const GeneratedBatch &finished);

        /** Takes the undesired chunks out of the frames; onlyOutside: those that do not touch the box of the plan. */
        void retireUndesired(bool onlyOutside);

        /** Lowers the undesired chunks whose place is full of desired ones, and raises those that are desired again. */
        void sinkReplaced();

        /** Frees the retired chunks that no frame in flight draws; true when there were any. */
        bool freeRetired();

        /** Frees the place and the BLAS of a chunk no frame draws. */
        void destroy(Chunk &chunk);

        /** Waits for the background work and throws its results away. */
        void finishWork();

    public:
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
    };
} // namespace merutilm::biome
