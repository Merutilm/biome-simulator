//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <future>
#include <glm/glm.hpp>
#include <vector>
#include <vulkan-helper/engine/Engine.hpp>
#include <vulkan-helper/engine/context/BufferContext.hpp>

namespace vkh = merutilm::vkh;

namespace merutilm::biome {

    /**
     * The net of the streams (terrain/Drainage.hpp) in a square of tiles around a point, for the shaders that carve the rivers
     * (WaterNet in density.glsl). It is put together in the background and replaced once the point entered another tile.
     */
    class DrainageBuffer {
        /** What the buffer holds, as the shaders read it. */
        struct Contents {
            glm::ivec2 centre = {};
            uint32_t seed = 0;
            std::vector<glm::uvec4> words = {};
        };

        // the largest net of 5 x 5 tiles seen: 10 MiB
        static constexpr size_t BYTES_PER_TILE = 700 << 10;
        vkh::Engine &engine;
        vkh::WindowContext &wc;

        // tiles along a side, odd
        int side;
        vkh::BufferContext buffer{};
        std::future<Contents> pending = {};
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

        /** Whether the net reaches at least one tile beyond the one of xz on every side. */
        [[nodiscard]] bool covers(glm::vec2 xz, uint32_t worldSeed) const;

        /**
         * Moves the net along with a point. wait: until it covers the point. Returns whether the buffer has changed.
         */
        bool follow(glm::vec2 xz, uint32_t worldSeed, bool wait);

    private:
        /** Computes the tiles on several threads and puts them together. */
        static Contents assemble(glm::ivec2 centre, uint32_t seed, int side, size_t capacity);

        void upload(const Contents &contents);
    };
} // namespace merutilm::biome
