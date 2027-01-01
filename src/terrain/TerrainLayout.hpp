//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// C++ mirrors of shaders/include/terrain_common.glsl and scene_common.glsl.

#pragma once
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>

namespace merutilm::biome {

    namespace Constants {
        static constexpr uint32_t WORLD_SEED = 1337;   // default; the options menu can change it
        static constexpr float BASE_VOXEL = 2.0f;      // LOD 0 voxel (m); level k uses BASE_VOXEL * 2^k
        static constexpr int32_t CHUNK_CELLS = 32;         // cells per chunk edge, every level
        static constexpr uint32_t CHUNK_SAMPLES = CHUNK_CELLS + 3; // samples -1 .. 33 (gradient padding)
        static constexpr uint32_t FACE_SAMPLES = CHUNK_CELLS * 2 + 1; // transition face lattice per edge (half voxels)
        static constexpr int32_t HOLE_CHUNKS = 4;          // the hole of level k is HOLE_CHUNKS^3 level-k chunks
        static constexpr uint32_t NO_TRANSITION = 7;   // ChunkPassParams::b.z & 7 when the chunk has no transition face
        static constexpr double CHUNK_SIZE0 = CHUNK_CELLS * BASE_VOXEL; // 64 m, must equal CHUNK_SIZE0 in GLSL
        static constexpr int32_t RING_HALF = 4;            // a level spans 2 * RING_HALF chunks per axis
        static constexpr int32_t MAX_LEVELS = 8;

        // half the voxels of LOD 0: a ring of its own around a camera in the caves (RingPlanner::inCaves)
        static constexpr int32_t CAVE_LEVEL = -1;
        static constexpr float SEA_LEVEL = 0.0f;       // must equal SEA_LEVEL in scene_common.glsl
        // shared-vertex pools: 16-byte vertices + uint16 indices (local to the chunk's vertexOffset)
        static constexpr uint32_t POOL_VERTICES = 4u << 20;  // 64 MiB; clamped to maxStorageBufferRange
        static constexpr uint32_t POOL_TRIANGLES = 6u << 20; // 36 MiB of indices
        static constexpr uint32_t MAX_CHUNK_VERTICES = 65535; // uint16 indices
        static constexpr uint32_t LATTICE_POINTS = CHUNK_CELLS + 1; // cell corners per axis
        static constexpr uint32_t MAX_CHUNK_SLOTS = 4096;
        static constexpr uint32_t MAX_VEGETATION_INSTANCES = 24576;      // TLAS (shadow casters)
        static constexpr uint32_t MAX_VEGETATION_DRAWS = 65536;          // drawn instances per frame
        static constexpr uint8_t TERRAIN_RAY_MASK = 0x01;
        static constexpr uint8_t VEGETATION_RAY_MASK = 0x02;

        // with VEGETATION_RAY_MASK: boulders
        static constexpr uint8_t ROCK_RAY_MASK = 0x04;

        // with TERRAIN_RAY_MASK: the chunks of the plan, without those that only wait for the ones that replace them
        static constexpr uint8_t PLANNED_RAY_MASK = 0x08;
        static constexpr uint32_t MAX_TLAS_INSTANCES = MAX_CHUNK_SLOTS + MAX_VEGETATION_INSTANCES;
        // TLAS instanceCustomIndex: terrain = chunk slot, vegetation = this bit | vegetation instance index
        static constexpr uint32_t VEGETATION_INSTANCE_BIT = 0x800000;
        static constexpr uint32_t ROCK_INSTANCE_BIT = 0x400000; // with VEGETATION_INSTANCE_BIT: boulders, dripstones

        // with VEGETATION_INSTANCE_BIT: crystals (ROCK_INSTANCE_BIT, too) and mushrooms
        static constexpr uint32_t GLOW_INSTANCE_BIT = 0x200000;
        static constexpr uint32_t BATCH_CHUNKS = 16;
        static constexpr uint32_t LOCAL_SIZE = 4;
        // density = (h - y) * 0.12 + noise * (1.2 + 2.5 m)  =>  the surface lies within +-31 m of h (caves only lower it)
        static constexpr float SURFACE_NOISE_MARGIN = 31.0f;
        // m, the world ends here in x and z (2^24): a float still holds whole metres, beyond it the terrain would fall apart
        static constexpr double WORLD_LIMIT = 16777216.0;

        // world floor, mirrored in density.glsl / scene_common.glsl: lava sea plane over a cavern floor
        static constexpr float MANTLE_LAVA_LEVEL = -15000.0f;
        static constexpr float MANTLE_FLOOR = -15060.0f;
        static constexpr float MANTLE_CEILING = -14700.0f;
        static constexpr float MAX_OCEAN_DEPTH = 14600.0f; // trench floors (base height)
        // y range holding the mantle cavern surfaces at any LOD: floor .. ceiling + 110 m, padded by the d noise
        static constexpr float MANTLE_BAND_MIN = MANTLE_FLOOR - 40.0f;
        static constexpr float MANTLE_BAND_MAX = MANTLE_CEILING + 110.0f + 40.0f;
    } // namespace Constants

    /** Density pass mode (ChunkPassParams::a.w). */
    enum class DensityMode : uint32_t { LATTICE = 0, TRANSITION_FACE = 1 };

    /** Extract pass mode bits (ChunkPassParams::a.w). */
    namespace ExtractMode {
        static constexpr uint32_t WRITE = 1;       // else count only
        static constexpr uint32_t TRANSITION = 2;  // transition cells of the face in b.z
        static constexpr uint32_t EDGES = 4;       // one shared vertex per intersected lattice edge
        // neither TRANSITION nor EDGES: regular cell triangles (indices into the edge vertices)
    } // namespace ExtractMode

    /** Push constant of chunk_density.comp / chunk_extract.comp (80 bytes). */
    struct alignas(16) ChunkPassParams {
        glm::vec4 origin;   // xyz: world position of cell (0,0,0), w: voxel size
        glm::uvec4 a;       // x: seed, y: scratch base (floats), z: batch slot, w: mode
        glm::uvec4 b;       // x: base triangle in the pool, y: triangle capacity,
                            // z: transition face (bits 0-2, 7 = none) | taper faces (bits 8-13)
        glm::vec4 hole;     // xyz: world min of the next finer level's region (HOLE_CHUNKS chunks of this level),
                            // w: that level's voxel size, 0 when the chunk does not touch it
        glm::uvec4 c;       // x: base vertex in the vertex pool, y: vertex capacity
    };
    static_assert(sizeof(ChunkPassParams) == 80);

    /** 16-byte vertex: chunk-local position (m) + octahedral normal (snorm16x2). Shared by the cells around its edge. */
    struct PackedVertex {
        glm::vec3 local;
        uint32_t normalOct;
    };
    static_assert(sizeof(PackedVertex) == 16);

    /**
     * Chunk table entry, indexed by the chunk slot (terrain.vert: gl_InstanceIndex; ray hits: instanceCustomIndex).
     * coordLevel: chunk coordinate in its level, level. mesh: base vertex, first triangle, triangle count,
     * 1: sunk by a voxel, as the chunks that replace it are there.
     */
    struct ChunkEntry {
        glm::ivec4 coordLevel;
        glm::uvec4 mesh;
    };
    static_assert(sizeof(ChunkEntry) == 32);

    inline uint32_t chunkSampleCount() {
        return static_cast<uint32_t>(Constants::CHUNK_SAMPLES * Constants::CHUNK_SAMPLES * Constants::CHUNK_SAMPLES);
    }

    inline uint32_t faceSampleCount() {
        return static_cast<uint32_t>(Constants::FACE_SAMPLES * Constants::FACE_SAMPLES);
    }

    /** Scratch floats per batch slot: lattice, then the transition face lattice. */
    inline uint32_t chunkScratchCount() { return chunkSampleCount() + faceSampleCount(); }

    /** Edge -> vertex table entries per batch slot: 3 edges per lattice point. */
    inline uint32_t chunkEdgeCount() {
        return static_cast<uint32_t>(Constants::LATTICE_POINTS * Constants::LATTICE_POINTS * Constants::LATTICE_POINTS * 3);
    }

    inline double chunkSize(const int32_t level) { return std::ldexp(Constants::CHUNK_SIZE0, level); }

    inline float voxelSize(const int32_t level) { return std::ldexp(Constants::BASE_VOXEL, level); }

    /** The nearest point within Constants::WORLD_LIMIT. */
    inline glm::dvec3 insideWorld(const glm::dvec3 p) {
        constexpr double LIMIT = Constants::WORLD_LIMIT;
        return {glm::clamp(p.x, -LIMIT, LIMIT), p.y, glm::clamp(p.z, -LIMIT, LIMIT)};
    }

    /** Origin (m) of a chunk of a level relative to the LOD-0 chunk reference; exact far from the world origin (terrain.vert). */
    inline glm::vec3 chunkOrigin(const glm::ivec3 coord, const int32_t level, const glm::ivec3 reference) {
        if (level < 0) return glm::vec3(coord - reference * (1 << -level)) * static_cast<float>(chunkSize(level));
        return glm::vec3(coord * (1 << level) - reference) * static_cast<float>(Constants::CHUNK_SIZE0);
    }
} // namespace merutilm::biome
