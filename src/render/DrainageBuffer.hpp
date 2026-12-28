//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <future>
#include <mutex>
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
        int side;
        vkh::BufferContext buffer{};
        std::future<WaterNet> pending = {};

        // held while the buffer is replaced and while another queue than that of the frames reads it
        std::mutex mutex = {};
        bool filled = false;
        glm::ivec2 centre = {};
        uint32_t seed = 0;

    public:
        DrainageBuffer(vkh::Engine &engine, vkh::WindowContext &wc, int side);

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

    private:
        void upload(const WaterNet &net);
    };
} // namespace merutilm::biome
