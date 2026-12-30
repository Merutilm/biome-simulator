//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <cstdint>
#include <future>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>
#include <glm/glm.hpp>
#include <vulkan-helper/engine/Engine.hpp>
#include <vulkan-helper/engine/context/BufferContext.hpp>
#include "../terrain/WaterNet.hpp"

namespace vkh = merutilm::vkh;

namespace merutilm::biome {

    /**
     * The net of the streams (terrain/Drainage.hpp) in a square of tiles around a point, for the shaders that carve the rivers
     * (WaterNet in density.glsl). It is put together in the background and replaced once the point entered another tile.
     */
    class DrainageBuffer {
    public:
        // m per texel: maps with a coarser one show no rivers, the net would not reach their edge (world_map.comp)
        static constexpr double MAP_DETAIL = 70.0;

    private:
        // the largest net of 5 x 5 tiles seen: 10 MiB
        static constexpr size_t BYTES_PER_TILE = 700 << 10;
        vkh::Engine &engine;
        vkh::WindowContext &wc;

        // tiles along a side, odd
        int32_t side;
        vkh::BufferContext buffer{};

        /** A net in a buffer that the device can copy from. */
        struct Staged {
            glm::ivec2 centre;
            uint32_t seed;
            vkh::BufferContext staging;
        };
        std::future<Staged> pending = {};

        // the buffer is replaced by the frames themselves (cmdUpload) instead of waiting for the device
        bool byFrames;
        std::optional<Staged> next = std::nullopt;

        // copied by frames that may still be in flight: how many frames ago
        std::vector<std::pair<vkh::BufferContext, uint32_t>> copied = {};

        // held while the buffer is replaced and while another queue than that of the frames reads it
        std::mutex mutex = {};
        bool filled = false;
        glm::ivec2 centre = {};
        uint32_t seed = 0;

    public:
        /** byFrames: a net that has arrived is copied by cmdUpload; only the queue of the frames may read the buffer. */
        DrainageBuffer(vkh::Engine &engine, vkh::WindowContext &wc, int32_t side, bool byFrames = false);

        ~DrainageBuffer();

        DrainageBuffer(const DrainageBuffer &) = delete;
        DrainageBuffer &operator=(const DrainageBuffer &) = delete;
        DrainageBuffer(DrainageBuffer &&) = delete;
        DrainageBuffer &operator=(DrainageBuffer &&) = delete;

        [[nodiscard]] const vkh::BufferContext &getBuffer() const { return buffer; }

        /** Whether the net knows the rivers of a whole rectangle of the world (x, z). */
        [[nodiscard]] bool holds(glm::vec2 from, glm::vec2 to, uint32_t worldSeed) const;

        [[nodiscard]] std::mutex &getMutex() { return mutex; }

        /** Whether the net reaches at least one tile beyond the one of xz on every side. */
        [[nodiscard]] bool covers(glm::vec2 xz, uint32_t worldSeed) const;

        /**
         * Moves the net along with a point. wait: until it covers the point. Returns whether the buffer has changed.
         */
        bool follow(glm::vec2 xz, uint32_t worldSeed, bool wait);

        /** Once per frame, before the shaders that read the net: records the copy of one that has arrived. */
        void cmdUpload(VkCommandBuffer cbh);

    private:
        /** Fills a staging buffer; on any thread. */
        [[nodiscard]] Staged stage(const WaterNet &net) const;

        /** Copies the net to the device and frees its staging buffer. */
        void upload(Staged &net);

        /** With barriers for the compute shaders before and after it. */
        void cmdCopy(VkCommandBuffer cbh, const Staged &net) const;
    };
} // namespace merutilm::biome
