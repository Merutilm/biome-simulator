//
// Created by Claude Opus 5.5 on 2026-12-23.
//

#pragma once
#include "MaterialBake.hpp"

#include <vulkan-helper/engine/Engine.hpp>
#include <vulkan-helper/engine/context/ImageContext.hpp>

namespace vkh = merutilm::vkh;

namespace merutilm::biome {

    /** Owner of the GPU copies; set before the scene pipelines are created (their descriptors sample them). */
    class MaterialTextures {
        vkh::Core &core;
        vkh::ImageContext albedo{};
        vkh::ImageContext surface{};
        static MaterialTextures *current;

    public:
        MaterialTextures(vkh::Engine &engine, vkh::WindowContext &wc, uint32_t size);

        ~MaterialTextures();

        MaterialTextures(const MaterialTextures &) = delete;
        MaterialTextures &operator=(const MaterialTextures &) = delete;
        MaterialTextures(MaterialTextures &&) = delete;
        MaterialTextures &operator=(MaterialTextures &&) = delete;

        [[nodiscard]] const vkh::ImageContext &getAlbedo() const { return albedo; }
        [[nodiscard]] const vkh::ImageContext &getSurface() const { return surface; }

        static MaterialTextures &get();
    };
} // namespace merutilm::biome
