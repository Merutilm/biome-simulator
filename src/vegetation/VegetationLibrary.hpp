//
// Created by Claude Opus 5.5 on 2026-12-23.
//

#pragma once
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vulkan-helper/engine/Engine.hpp>
#include "../terrain/TerrainAccel.hpp"
#include "TreeGenerator.hpp"

namespace merutilm::biome {

    /** Per-instance data read by vegetation.vert (gl_InstanceIndex = frame slice + instance). */
    struct VegetationInstanceGpu {
        glm::vec4 positionYaw; // xyz: position relative to the camera's LOD-0 chunk origin, w: yaw (rad)
        glm::vec4 params;      // x: uniform scale, y: albedo tint
    };
    static_assert(sizeof(VegetationInstanceGpu) == 32);

    /**
     * Trees and shrubs (design §3.4 / §3.5).
     * Placement: deterministic per 64 m cell on a worker thread (jittered grid hash -> climate / biome -> density
     * acceptance -> species by climate fitness -> ground height). Two layers: trees (cells within TREE_RADIUS) and
     * understory shrubs (cells within SHRUB_RADIUS, denser).
     * Meshes: generated on first use per (species, variant, LOD) on the main thread within a per-frame budget;
     * instances whose mesh is not ready yet fall back to another ready LOD or wait.
     * Drawing: per frame, LOD by distance, frustum culling, grouped by mesh into instanced draws.
     * Shadows: instances near the camera go into the TLAS (LOD 0 BLAS within LOD0_DISTANCE, LOD 1 BLAS beyond).
     * Meshes live in host-visible pools for now (device-local staging comes with the streaming work).
     */
    class VegetationLibrary {
    public:
        static constexpr double CELL_SIZE = 64.0;
        static constexpr double TREE_RADIUS = 720.0;
        static constexpr double SHRUB_RADIUS = 240.0;
        static constexpr float LOD0_DISTANCE = 45.0f;
        static constexpr float LOD1_DISTANCE = 200.0f;
        static constexpr float SHRUB_LOD0_DISTANCE = 22.0f;
        static constexpr float SHRUB_LOD1_DISTANCE = 80.0f;
        static constexpr float TREE_SHADOW_DISTANCE = 260.0f;
        static constexpr float SHRUB_SHADOW_DISTANCE = 60.0f;
        static constexpr uint32_t VERTEX_CAPACITY = 6u << 20; // 96 MiB
        static constexpr uint32_t INDEX_CAPACITY = 18u << 20; // 72 MiB

        struct Mesh {
            uint32_t vertexOffset = 0;
            uint32_t firstIndex = 0;
            uint32_t indexCount = 0;
            float height = 0;
            float radius = 0;
            vkh::AccelerationStructureContext blas = {};
            bool generated = false;
        };

        struct Instance {
            glm::dvec3 position;
            float yaw = 0;
            float scale = 1;
            float tint = 1;
            uint16_t species = 0;
            uint8_t variant = 0;
            bool understory = false;
        };

        struct Draw {
            uint32_t indexCount;
            uint32_t firstIndex;
            int32_t vertexOffset;
            uint32_t instanceCount;
            uint32_t firstInstance;
        };

        struct Stats {
            uint32_t treeCells = 0, shrubCells = 0, pendingJobs = 0;
            uint64_t instances = 0;
            uint32_t drawn = 0, draws = 0, shadowCasters = 0;
            uint64_t drawnTriangles = 0;
            uint32_t meshes = 0;
            uint64_t meshBytes = 0, blasBytes = 0;
        };

    private:
        using CellKey = uint64_t;

        /** Cell coordinates packed losslessly (32 bits each); the layer (trees / shrubs) selects the container. */
        static CellKey cellKey(const int32_t x, const int32_t z) {
            return (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) | static_cast<uint64_t>(static_cast<uint32_t>(z));
        }

        static int32_t cellX(const CellKey k) { return static_cast<int32_t>(static_cast<uint32_t>(k >> 32)); }

        static int32_t cellZ(const CellKey k) { return static_cast<int32_t>(static_cast<uint32_t>(k & 0xFFFFFFFFu)); }

        struct Job {
            int32_t x, z;
            bool shrubs;
        };

        vkh::Engine &engine;
        TerrainAccel &accel;
        uint32_t seed;
        vkh::BufferContext vertexBuffer = {};
        vkh::BufferContext indexBuffer = {};
        vkh::BufferContext instanceBuffer = {}; // VegetationInstanceGpu[MAX_FRAMES_IN_FLIGHT][MAX_VEGETATION_DRAWS]
        uint32_t verticesUsed = 0;
        uint32_t indicesUsed = 0;
        std::vector<Mesh> meshes = {}; // index = meshIndex(species, variant, lod)
        std::unordered_set<uint32_t> wantedMeshes = {};

        std::unordered_map<CellKey, std::vector<Instance>> cells[2] = {}; // [0] trees, [1] understory
        std::unordered_set<CellKey> requested[2] = {};
        float clearRadius = 0; // capture hook: no vegetation this close to the camera (horizontal)
        std::vector<Instance> explicitInstances = {}; // lineup preview; replaces placement while non-empty
        bool placementEnabled = true;

        // worker
        std::thread worker;
        std::mutex mutex;
        std::condition_variable wake;
        std::deque<Job> jobs = {};
        struct Finished {
            CellKey key;
            bool shrubs;
            std::vector<Instance> instances;
        };
        std::vector<Finished> finished = {};
        uint32_t busy = 0;
        bool stopping = false;

        std::vector<Draw> frameDraws = {};
        Stats stats = {};

        [[nodiscard]] static uint32_t meshIndex(const uint32_t species, const uint32_t variant, const uint32_t lod) {
            return (species * 4 + variant) * TREE_LODS + lod;
        }

        void workerLoop();

        bool generateMesh(uint32_t index);

    public:
        VegetationLibrary(vkh::Engine &engine, TerrainAccel &accel, uint32_t worldSeed);

        ~VegetationLibrary();

        VegetationLibrary(const VegetationLibrary &) = delete;

        VegetationLibrary &operator=(const VegetationLibrary &) = delete;

        /** Pure, thread-safe: the instances of one cell (trees or understory layer). */
        static std::vector<Instance> placeCell(uint32_t seed, int32_t cellX, int32_t cellZ, bool shrubs);

        /** Requests / drops cells around the camera, merges finished cells, generates wanted meshes (budget). */
        void update(const glm::dvec3 &camera);

        /** True when no placement job is pending and every mesh drawn last frame is generated. */
        [[nodiscard]] bool settled();

        /** Lineup preview: one column per species (non-cave, non-understory first), one row per variant. */
        void placeLineup(const glm::dvec3 &centre, uint32_t variants);

        void setPlacementEnabled(const bool enabled) { placementEnabled = enabled; }

        void clearCells();

        /**
         * Per frame: LOD / culling / grouping; writes this frame's GPU instances and the TLAS instances at
         * tlasInstances. Returns the number of TLAS instances written.
         */
        uint32_t writeFrame(uint32_t frameIndex, const glm::dvec3 &camera, const glm::ivec3 &cameraChunk0,
                            const glm::mat4 &viewProjRelative, VkAccelerationStructureInstanceKHR *tlasInstances,
                            uint32_t tlasCapacity);

        [[nodiscard]] const std::vector<Draw> &getFrameDraws() const { return frameDraws; }

        [[nodiscard]] const vkh::BufferContext &getVertexBuffer() const { return vertexBuffer; }

        [[nodiscard]] const vkh::BufferContext &getIndexBuffer() const { return indexBuffer; }

        [[nodiscard]] const vkh::BufferContext &getInstanceBuffer() const { return instanceBuffer; }

        [[nodiscard]] const Stats &getStats() const { return stats; }

        /** Instances of the explicit lineup (preview helpers). */
        [[nodiscard]] const std::vector<Instance> &getExplicitInstances() const { return explicitInstances; }

        /** Height / radius of a mesh (generates LOD 0 if needed). */
        Mesh &mesh(uint32_t species, uint32_t variant, uint32_t lod);
    };
} // namespace merutilm::biome
