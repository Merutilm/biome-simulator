//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <unordered_map>
#include <vulkan-helper/engine/Engine.hpp>
#include "../terrain/ChunkStreamer.hpp"
#include "../vulkan/GrassComputePipelines.hpp"
#include "TreeGenerator.hpp"
#include "TroddenMap.hpp"

namespace merutilm::biome {

    /**
     * GPU grass (design §3.4): tufts are generated on the GPU on the terrain mesh of LOD-0 chunks within RADIUS
     * (grass_generate.comp, once per chunk, needs the chunk's BLAS in this frame's TLAS for the covered-ground test)
     * into fixed slots of one tuft pool. Per frame grass_cull.comp thins by distance, culls by frustum and writes the
     * visible list + indirect command; grass.vert draws it (one vkCmdDrawIndirect).
     * Slots are recycled only MAX_FRAMES_IN_FLIGHT + 1 frames after release, so no in-flight frame sees a slot change.
     */
    class GrassSystem {
    public:
        static constexpr uint32_t SLOTS = 48;
        static constexpr uint32_t SLOT_CAPACITY = 174592;    // grass.vert TUFTS_PER_SLOT; pool < 128 MiB (one SSBO)
        static constexpr uint32_t MAX_VISIBLE = 1u << 20;    // per frame
        static constexpr float RADIUS = 150.0f;              // grass.vert GRASS_RADIUS
        static constexpr uint32_t GENERATIONS_PER_FRAME = 8;
        static constexpr uint32_t VERTICES_PER_TUFT = GRASS_TUFT_TRIANGLES * 3;
        static constexpr uint32_t COMMAND_STRIDE = 32;       // 8 uints per frame

        // grass_tuft.glsl packSeenTuft
        static constexpr uint32_t WORDS_PER_VISIBLE = 3;
        static_assert(SLOTS * SLOT_CAPACITY <= 1u << 23);

        struct Stats {
            uint32_t slotsUsed = 0;
            uint32_t pending = 0;
            uint64_t generatedTufts = 0;
        };

    private:
        struct SlotState {
            glm::ivec3 coord;
            uint32_t tableSlot;
            bool active;
            uint64_t freeAt;      // frame number from which the slot may be reused (released slots)
            uint64_t generatedAt; // frame number of the generation dispatch
        };
        static constexpr uint32_t EMPTY_CHUNK = UINT32_MAX - 1; // slotByChunk: generated, no tufts (slot released)
        std::unordered_map<uint64_t, uint32_t> emptyChunkTable = {}; // chunk -> table slot of empty chunks

        vkh::Engine &engine;
        vkh::WindowContext &wc;
        std::vector<std::unique_ptr<vkh::PipelineConfigurator>> configurators = {};
        CPCGrassGenerate *generatePass = nullptr;
        CPCGrassCull *cullPass = nullptr;

        vkh::BufferContext variantBuffer = {};  // host: VegetationVertex[GRASS_VARIANTS * VERTICES_PER_TUFT]
        vkh::BufferContext tuftBuffer = {};     // device: Tuft[SLOTS * SLOT_CAPACITY]
        vkh::BufferContext slotChunkBuffer = {};// host: ivec4[SLOTS]
        vkh::BufferContext slotActiveBuffer = {};// host: uint[MAX_FRAMES_IN_FLIGHT][SLOTS]
        vkh::BufferContext counterBuffer = {};  // host: uint[SLOTS]
        vkh::BufferContext visibleBuffer = {};  // device: uint[MAX_FRAMES_IN_FLIGHT][MAX_VISIBLE][WORDS_PER_VISIBLE]
        vkh::BufferContext commandBuffer = {};  // host: per frame 8 uints (VkDrawIndirectCommand + counter)

        // device: Press[TroddenMap::SIDE][TroddenMap::SIDE]
        vkh::BufferContext troddenBuffer = {};

        std::vector<SlotState> slots;
        std::unordered_map<uint64_t, uint32_t> slotByChunk = {};
        std::vector<ChunkStreamer::ResidentChunk> pending = {};
        TroddenMap trodden = {};
        uint64_t frameNumber = 0;
        Stats stats = {};

        static uint64_t chunkKey(const glm::ivec3 c) {
            return (static_cast<uint64_t>(static_cast<uint32_t>(c.x) & 0x1FFFFF) << 42) |
                   (static_cast<uint64_t>(static_cast<uint32_t>(c.y) & 0x1FFFFF) << 21) |
                   (static_cast<uint64_t>(static_cast<uint32_t>(c.z) & 0x1FFFFF));
        }

    public:
        GrassSystem(vkh::Engine &engine, vkh::WindowContext &wc, ChunkStreamer &streamer, uint32_t worldSeed);

        ~GrassSystem();

        GrassSystem(const GrassSystem &) = delete;

        GrassSystem &operator=(const GrassSystem &) = delete;

        /** Releases slots of chunks that left the radius (or were remeshed), queues new chunks (nearest first). */
        void update(const ChunkStreamer &streamer, const glm::dvec3 &camera);

        /**
         * Records this frame's generation dispatches (after the TLAS build) and the cull + finalize passes.
         * cameraChunk / cameraFrac / viewProj: the scene's camera-relative frame, moment: time and weather of the scene.
         */
        void cmdFrame(VkCommandBuffer cbh, uint32_t frameIndex, uint32_t seed, const glm::ivec3 &cameraChunk,
                      const glm::vec3 &cameraFrac, const glm::mat4 &viewProjRelative, GrassMoment moment);

        /** Nothing left to generate, or every slot holds a nearer chunk (the rest waits for slots). */
        [[nodiscard]] bool settled() const {
            if (pending.empty()) return true;
            for (const SlotState &s: slots) {
                if (!s.active && s.tableSlot == UINT32_MAX && s.freeAt <= frameNumber) return false;
            }
            return true;
        }

        /** Where steps lay the grass down. */
        [[nodiscard]] TroddenMap &getTrodden() { return trodden; }

        [[nodiscard]] const Stats &getStats() const { return stats; }

        [[nodiscard]] const vkh::BufferContext &getVariantBuffer() const { return variantBuffer; }

        [[nodiscard]] const vkh::BufferContext &getTuftBuffer() const { return tuftBuffer; }

        [[nodiscard]] const vkh::BufferContext &getSlotChunkBuffer() const { return slotChunkBuffer; }

        [[nodiscard]] const vkh::BufferContext &getVisibleBuffer() const { return visibleBuffer; }

        [[nodiscard]] const vkh::BufferContext &getCommandBuffer() const { return commandBuffer; }

    private:
        /** Copies what has changed in the map of the trodden grass. */
        void cmdUploadTrodden(VkCommandBuffer cbh);
    };
} // namespace merutilm::biome
