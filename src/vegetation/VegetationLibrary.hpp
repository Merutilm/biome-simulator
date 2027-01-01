//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include "Webs.hpp"
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vulkan-helper/engine/accel/BlasBuilder.hpp>
#include <vulkan-helper/engine/Engine.hpp>
#include "GroundPlacement.hpp"
#include "NearCards.hpp"
#include "SnowHost.hpp"
#include "TreeGenerator.hpp"
#include "TrunkParts.hpp"

namespace merutilm::biome {

    /** Per-instance data read by vegetation.vert (gl_InstanceIndex = frame slice + instance). */
    struct VegetationInstanceGpu {
        // xyz: position relative to the camera's LOD-0 chunk origin, w: yaw (rad)
        glm::vec4 positionYaw;

        // x: scale, y: albedo tint + 4 (MaterialLayer; plants: + 64 LeafShape; mounds: + 64 (that of the ground + 1)),
        // z: InstanceKind, plants + flexibility / 5, w: vertical / horizontal scale;
        // plants: moss (0 .. 15) + reach of the twigs / 8; roots: moss; parts and twigs: number of their tree
        glm::vec4 params;

        // xy: slope of the ground, z: its height above the instance (m), w: biome 6 | biome 6 | blend 6 | moss 6 as a number; -1: no soil
        glm::vec4 foot = {0, 0, 0, -1};

        // m sideways per m of height, rad: how the wind bends the instance of the TLAS; x of a plant without flexibility: Plant::tilt.
        // Roots and dried puddles: GroundPatch::bend, mounds: twist is the place of their GroundRelief in the buffer
        glm::vec2 lean = {0, 0};
        float twist = 0;

        // bits 0-6 load of snow, 7 frozen, 8-23 boughs that have shed theirs, 24 cushion, 25-31 how high it stands; no cushions: 31 an animal may shade it
        uint32_t snow = 0;
    };
    static_assert(sizeof(VegetationInstanceGpu) == 64);

    /**
     * Trees and shrubs (design §3.4 / §3.5).
     * Placement: deterministic per 64 m cell on a worker thread (jittered grid hash -> climate / biome -> density
     * acceptance -> species by climate fitness -> ground height). Layers: trees (cells within TREE_RADIUS) and
     * understory shrubs (cells within SHRUB_RADIUS, denser).
     * What stands in the caves (placeCaveObjects) forms a third layer in cubic cells, only while the camera is near the caves.
     * Meshes: generated on first use per (species, variant, LOD) on the main thread within a per-frame budget;
     * instances whose mesh is not ready yet fall back to another ready LOD or wait.
     * Drawing: per frame, LOD by distance, frustum culling, grouped by mesh into instanced draws.
     * Shadows: instances near the camera go into the TLAS (BLAS of the drawn LOD).
     * Meshes live in device-local pools: both passes read them in every frame, over PCIe that took 2 .. 4.5 ms.
     */
    class VegetationLibrary {
    public:
        static constexpr double CELL_SIZE = 64.0; // = PLANT_CELL = CAVE_CELL
        static constexpr double TREE_RADIUS = 720.0;

        // m, horizontal: between these the trees give way to the impostors one by one (also in far_trees.vert)
        static constexpr float IMPOSTORS_FROM = 520.0f;
        static constexpr float IMPOSTORS_ONLY = 700.0f;
        static constexpr double SHRUB_RADIUS = 240.0;
        static constexpr double CAVE_RADIUS = 100.0;

        // what lies on the ground (placeGroundThings): m to the camera, m that it lies below the open ground at most, m over which it sinks
        static constexpr double GROUND_RADIUS = 48.0;
        static constexpr double GROUND_MAX_DEPTH = 40.0;
        static constexpr float GROUND_SINKS_OVER = 8.0f;
        static constexpr float GROUND_LOD0_DISTANCE = 9.0f;
        static constexpr double CAVE_MAX_ALTITUDE = 5.0; // m above the ground where they are still placed

        // depth of the camera (m) from which on the caves are placed before the plants
        static constexpr double IN_CAVES_DEPTH = 15.0;
        static constexpr float LOD0_DISTANCE = 45.0f;
        static constexpr float LOD1_DISTANCE = 100.0f;

        // the smaller plants and the caves have neither LOD 2 nor LOD 4
        static constexpr float LOD2_DISTANCE = 200.0f;
        static constexpr float LOD3_DISTANCE = 380.0f;
        static constexpr float SHRUB_LOD0_DISTANCE = 22.0f;
        static constexpr float SHRUB_LOD1_DISTANCE = 80.0f;
        static constexpr float CAVE_LOD0_DISTANCE = 12.0f;
        static constexpr float CAVE_LOD1_DISTANCE = 35.0f;

        // m: every tree casts shadows; up to here the ones out of sight, too, beyond only those around the picture
        static constexpr float ALL_CASTERS_DISTANCE = 260.0f;
        static constexpr float CASTER_MARGIN = 120.0f;
        static constexpr float SHRUB_SHADOW_DISTANCE = 60.0f;
        static constexpr float CAVE_SHADOW_DISTANCE = 60.0f;
        static constexpr uint32_t VERTEX_CAPACITY = POOL_VERTICES;
        static constexpr uint32_t INDEX_CAPACITY = POOL_INDICES;

        // up to here (m) the parts of a tree (partsOf) are looked up; each kind ends earlier (partRange)
        static constexpr float PARTS_DISTANCE = 60.0f;

        // leaf cards open into twigs within so many of their lengths, where they stand dense within fewer: not more of them than TWIG_BUDGET
        static constexpr float TWIG_REACH = 4.0f;
        static constexpr uint32_t TWIG_BUDGET = 512;

        // lengths of the card up to which the leaves of a twig are bent (LOD 0)
        static constexpr float TWIG_LOD0_REACH = 1.5f;

        enum class Layer : uint8_t { TREES, SHRUBS, CAVES, GROUND };
        static constexpr size_t LAYERS = 4;

        // meshes of a species and variant: the LODs, the snow on it, its roots (two LODs)
        static constexpr uint32_t SNOW_SLOT = TREE_LODS;
        static constexpr uint32_t ROOT_SLOT = SNOW_SLOT + 1;
        static constexpr uint32_t MESH_SLOTS = ROOT_SLOT + 2;

        // m: the cushions of snow sink into what they lie on
        static constexpr float CUSHIONS_FROM = 18.0f;
        static constexpr float CUSHIONS_GONE = 27.0f;

        // m: trees that can let their snow fall
        static constexpr float SNOW_HOSTS = 40.0f;

        // a load (0 .. 127) that makes cushions
        static constexpr uint8_t CUSHION_LOAD = 24;

        /** Placement cell: columns (y = 0) for the plants, cubes for the caves. */
        struct CellKey {
            int32_t x = 0, y = 0, z = 0;

            bool operator==(const CellKey &) const = default;
        };

        struct Mesh {
            uint32_t vertexOffset = 0;
            uint32_t firstIndex = 0;
            uint32_t indexCount = 0;
            float height = 0;
            float radius = 0;

            // VegetationMesh::flexibility
            float flexibility = 1;
            TrunkForm form = {};

            // of LOD 0, where they open into twigs
            std::shared_ptr<const NearCards> cards = {};

            // VegetationMesh::boughs
            std::vector<glm::vec4> boughs = {};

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
            Layer layer = Layer::TREES;
            float stretch = 1; // vertical scale / scale

            // Plant::tilt
            float tilt = 0;

            // Plant::damp, Plant::temperature
            float damp = 0;
            float temperature = 0;

            // Plant: the ground around it
            glm::vec2 slope = {0, 0};
            float ground = 0;
            uint32_t soil = UINT32_MAX;

            // Plant::snow, Plant::frozen
            uint8_t snow = 0;
            bool frozen = false;

        };

        struct Draw {
            uint32_t indexCount;
            uint32_t firstIndex;
            int32_t vertexOffset;
            uint32_t instanceCount;
            uint32_t firstInstance;

            // no leaf cards to cut out (OPAQUE_LOD)
            bool opaque;

            // SNOW_SLOT
            bool cushion;
        };

        struct Stats {
            uint32_t treeCells = 0, shrubCells = 0, caveCells = 0, pendingJobs = 0;
            uint32_t pendingMeshes = 0;
            uint64_t instances = 0;
            uint32_t drawn = 0, draws = 0, shadowCasters = 0;
            uint64_t drawnTriangles = 0;
            uint32_t meshes = 0;
            uint64_t meshBytes = 0, blasBytes = 0;
        };

    private:
        // a card that may open, seen from the camera
        struct NearCard {
            // lengths of the card between it and the eye
            float lengths;

            // its tree in the list of the visible instances
            uint32_t tree;

            // number of its first vertex in the pool
            uint32_t first;
            LeafShape shape;
            glm::vec3 centre;
            float length;

            // m above the root
            float height;
        };

        struct Cell {
            std::vector<Instance> instances;

            // Layer::GROUND
            std::vector<GroundThing> things = {};
        };

        struct CellHash {
            size_t operator()(const CellKey &k) const {
                return static_cast<uint32_t>(k.x) * 0x9E3779B1u ^ static_cast<uint32_t>(k.y) * 0x85EBCA77u ^
                       static_cast<uint32_t>(k.z) * 0xC2B2AE3Du;
            }
        };

        struct Job {
            CellKey key;
            Layer layer;
        };

        vkh::Engine &engine;
        uint32_t seed;
        vkh::BufferContext vertexBuffer = {};
        vkh::BufferContext indexBuffer = {};
        vkh::BufferContext instanceBuffer = {}; // VegetationInstanceGpu[MAX_FRAMES_IN_FLIGHT][MAX_VEGETATION_DRAWS]

        // one thread at a time puts meshes into the pools: the mesh worker, or the lineup
        std::mutex uploadMutex = {};
        vkh::CommandPool commandPool;
        vkh::BlasBuilder blasBuilder;
        uint32_t verticesUsed = 0;
        uint32_t indicesUsed = 0;

        std::vector<Mesh> meshes = {}; // index = meshIndex(species, variant, lod)
        std::unordered_set<uint32_t> wantedMeshes = {};

        // of wantedMeshes: given to the mesh worker
        std::unordered_set<uint32_t> requestedMeshes = {};

        // index: Layer
        std::unordered_map<CellKey, Cell, CellHash> cells[LAYERS] = {};
        std::unordered_set<CellKey, CellHash> requested[LAYERS] = {};
        float clearRadius = 0; // capture hook: no vegetation this close to the camera (horizontal)
        std::vector<Instance> explicitInstances = {}; // lineup preview; replaces placement while non-empty
        bool placementEnabled = true;

        // worker
        std::thread worker;
        std::thread meshWorker;
        std::mutex mutex;
        std::condition_variable wake;
        std::deque<Job> jobs = {};
        struct Finished {
            Job job;
            std::vector<Instance> instances;
            std::vector<GroundThing> things = {};
        };
        std::vector<Finished> finished = {};
        std::condition_variable meshWake;
        std::deque<uint32_t> meshJobs = {};
        std::deque<std::pair<uint32_t, Mesh>> finishedMeshes = {};
        uint32_t busy = 0;
        bool stopping = false;

        std::vector<Draw> frameDraws = {};
        std::vector<SnowHost> snowHosts = {};
        BareBoughs bareBoughs = {};

        // setAnimals
        std::vector<glm::dvec4> animals = {};
        glm::vec3 animalSun = {0, 1, 0};
        Stats stats = {};

        // what grows on the trees that have come near, by a number of the tree
        std::unordered_map<uint64_t, std::vector<TreePart>> treeParts = {};

        // in the shrubs that may carry one and have come near, by their dice
        std::unordered_map<uint32_t, std::optional<Web>> shrubWebs = {};

        // reach of the twigs in the last frame, where and when that was
        float twigReach = 0;
        glm::dvec3 twigEye = {1e9, 0, 0};
        float twigTime = 0;

        /** The parts of a tree whose LOD 0 is there. */
        [[nodiscard]] const std::vector<TreePart> &partsOn(const Instance &tree);

        /** Whether the meshes of a twig are there; asks for them otherwise. */
        [[nodiscard]] bool twigReady(LeafShape shape);

        /** Reach of the twigs in this frame, from the nearest TWIG_BUDGET + 1 distances of cards: never jumps outward, or leaves would leap. */
        void moveTwigReach(const glm::dvec3 &camera, float time, std::vector<NearCard> &near);

        /** slot: LOD, SNOW_SLOT or ROOT_SLOT. */
        [[nodiscard]] static uint32_t meshIndex(const uint32_t species, const uint32_t variant, const uint32_t slot) {
            return (species * 4 + variant) * MESH_SLOTS + slot;
        }

        void workerLoop();

        void meshWorkerLoop();

        /** Pure, thread-safe: the mesh of an index of meshes. */
        [[nodiscard]] VegetationMesh generateMesh(uint32_t index) const;

        /** Generates a mesh, puts it into the pools and builds its BLAS (waits for the device). Thread-safe. */
        [[nodiscard]] Mesh createMesh(uint32_t index);

        /** From now on the frames draw the mesh. */
        void installMesh(uint32_t index, const Mesh &created);

        /** Gives the wanted meshes to the worker and installs what it has finished. */
        void updateMeshes();

        /** Copies a mesh to the end of the pools (verticesUsed, indicesUsed) and waits for it. */
        void uploadMesh(const VegetationMesh &generated);

    public:
        VegetationLibrary(vkh::Engine &engine, uint32_t worldSeed);

        ~VegetationLibrary();

        VegetationLibrary(const VegetationLibrary &) = delete;

        VegetationLibrary &operator=(const VegetationLibrary &) = delete;

        /** Pure, thread-safe: the instances of one cell. */
        static std::vector<Instance> placeCell(uint32_t seed, const CellKey &key, Layer layer);

        /** Requests / drops cells around the camera, merges finished cells and meshes.
         *  cameraDepth: below the terrain surface (m, < 0 above). */
        void update(const glm::dvec3 &camera, double cameraDepth);

        /** True when no placement job is pending and every mesh drawn last frame is generated. */
        [[nodiscard]] bool settled();

        /** Lineup preview: one column per species (non-cave, non-understory first), one row per variant. */
        void placeLineup(const glm::dvec3 &centre, uint32_t variants);

        void setPlacementEnabled(const bool enabled) { placementEnabled = enabled; }

        void clearCells();

        /**
         * Per frame: LOD / culling / grouping; writes this frame's GPU instances and the TLAS instances at
         * tlasInstances. time: of the wind (s), gale: calc::gale_share. Returns the number of TLAS instances written.
         */
        uint32_t writeFrame(uint32_t frameIndex, const glm::dvec3 &camera, const glm::ivec3 &cameraChunk0,
                            const glm::mat4 &viewProjRelative, float time, float gale,
                            VkAccelerationStructureInstanceKHR *tlasInstances, uint32_t tlasCapacity);

        /** The webs of spiders within reach (m) of the camera, the nearest first. */
        [[nodiscard]] std::vector<Web> websNear(const glm::dvec3 &camera, double reach = DEW_WEB_REACH);

        [[nodiscard]] const std::vector<Draw> &getFrameDraws() const { return frameDraws; }

        /** The trees of the last writeFrame whose boughs can let their snow fall. */
        [[nodiscard]] const std::vector<SnowHost> &getSnowHosts() const { return snowHosts; }

        /** Boughs without cushions, from the next writeFrame on. */
        void setBareBoughs(const BareBoughs &boughs) { bareBoughs = boughs; }

        /** Balls around the animals near the camera (x, y, z, radius) and the direction of the sun, for the plants that they shade in the next frame. */
        void setAnimals(const std::vector<glm::dvec4> &balls, const glm::vec3 &sunDir) {
            animals = balls;
            animalSun = sunDir;
        }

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
