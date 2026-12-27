//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <vulkan-helper/engine/Engine.hpp>

namespace vkh = merutilm::vkh;

namespace merutilm::biome {

    /** The tables of FarTrees on the GPU for far_trees.vert: the shapes, then the lots. They never change. */
    class FarTreeBuffer {
        vkh::Core &core;
        vkh::BufferContext buffer{};

    public:
        FarTreeBuffer(vkh::Engine &engine, vkh::WindowContext &wc);

        ~FarTreeBuffer();

        FarTreeBuffer(const FarTreeBuffer &) = delete;
        FarTreeBuffer &operator=(const FarTreeBuffer &) = delete;
        FarTreeBuffer(FarTreeBuffer &&) = delete;
        FarTreeBuffer &operator=(FarTreeBuffer &&) = delete;

        [[nodiscard]] const vkh::BufferContext &getBuffer() const { return buffer; }
    };
} // namespace merutilm::biome
