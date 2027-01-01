//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <memory>
#include <mutex>
#include <vector>
#include <vulkan-helper/engine/Engine.hpp>
#include "../render/DrainageBuffer.hpp"
#include "../vulkan/TerrainComputePipelines.hpp"
#include <vulkan-helper/engine/accel/BlasBuilder.hpp>
#include "ChunkKey.hpp"
#include "ChunkPools.hpp"

namespace merutilm::biome {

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

    /** A generated chunk. */
    struct Chunk {
        ChunkRange range = {};

        // compacted, shadows / ray queries; not valid without triangles
        vkh::AccelerationStructureContext blas = {};

        // false: has triangles, but there was no place in the pools
        bool placed = true;

        [[nodiscard]] bool meshed() const { return range.slot != UINT32_MAX; }
    };

    /** What ChunkGenerator made of a batch. */
    struct GeneratedBatch {
        std::vector<ChunkKey> keys = {};

        // of keys
        std::vector<Chunk> chunks = {};

        // the batch from its start to its end
        double milliseconds = 0;
    };

    /**
     * Generates the meshes of chunks on the background compute queue, for a thread of its own (one at a time).
     *
     * Per batch of up to BATCH_CHUNKS: density (+ transition face) -> count -> place in the pools -> extract (regular +
     * transition cells) -> BLAS. Level-k chunks sharing a face with the hole carry Transvoxel transition cells on that
     * face, so the levels meet without cracks.
     */
    class ChunkGenerator {
        vkh::Engine &engine;
        DrainageBuffer &waterNet;
        ChunkPools &pools;
        const vkh::BufferContext &vertexBuffer;
        const vkh::BufferContext &indexBuffer;
        vkh::CommandPool commandPool;
        vkh::BlasBuilder blasBuilder;
        std::vector<std::unique_ptr<vkh::PipelineConfigurator>> computeConfigurators = {};
        CPCChunkDensity *densityPass = nullptr;
        CPCChunkExtract *extractPass = nullptr;

        vkh::BufferContext scratchBuffer = {};

        // per batch slot: lattice edge -> local vertex
        vkh::BufferContext edgeBuffer = {};

        // per batch slot: vertices, triangles
        vkh::BufferContext countBuffer = {};

        // TransvoxelTables
        vkh::BufferContext cellTableBuffer = {};

        uint32_t validatedBatches = 0;
        ChunkValidation validation = {};

        // transition face lattice vs CPU
        ChunkValidation faceValidation = {};

    public:
        /** The buffers of the pools belong to ChunkStreamer. */
        ChunkGenerator(vkh::Engine &engine, vkh::WindowContext &wc, DrainageBuffer &waterNet, ChunkPools &pools,
                       const vkh::BufferContext &vertexBuffer, const vkh::BufferContext &indexBuffer);

        ~ChunkGenerator();

        ChunkGenerator(const ChunkGenerator &) = delete;

        ChunkGenerator &operator=(const ChunkGenerator &) = delete;

        ChunkGenerator(ChunkGenerator &&) = delete;

        ChunkGenerator &operator=(ChunkGenerator &&) = delete;

        /** Generates 1 .. BATCH_CHUNKS chunks and waits for the device. */
        [[nodiscard]] GeneratedBatch generate(std::vector<ChunkKey> keys, uint32_t seed);

        /** Compares the next batches with the CPU again. Not while a batch is generated, like the getters. */
        void restartValidation();

        [[nodiscard]] const ChunkValidation &getValidation() const { return validation; }

        [[nodiscard]] const ChunkValidation &getFaceValidation() const { return faceValidation; }

    private:
        /** Gives every chunk with triangles its place in the pools, the others stay empty. counts: vertices, triangles. */
        void allocate(std::vector<Chunk> &chunks, const std::vector<uint32_t> &counts);

        /** Builds the BLAS of the meshes just written. */
        void buildBlas(std::vector<Chunk> &chunks);

        void validateSlot0(const ChunkPassParams &params);

        void validateFace(uint32_t batchSlot, const ChunkPassParams &params);
    };
} // namespace merutilm::biome
