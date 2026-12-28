//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include "MaterialSet.hpp"

#include <vulkan-helper/engine/Engine.hpp>
#include <vulkan-helper/engine/context/ImageContext.hpp>

namespace vkh = merutilm::vkh;

namespace merutilm::biome {

    /** Owner of the GPU copies of MaterialSet; set before the scene pipelines are created (their descriptors sample them). */
    class MaterialTextures {
        vkh::Core &core;
        vkh::ImageContext albedo{};
        vkh::ImageContext surface{};
        static MaterialTextures *current;

    public:
        MaterialTextures(vkh::Engine &engine, vkh::WindowContext &wc);

        ~MaterialTextures();

        MaterialTextures(const MaterialTextures &) = delete;
        MaterialTextures &operator=(const MaterialTextures &) = delete;
        MaterialTextures(MaterialTextures &&) = delete;
        MaterialTextures &operator=(MaterialTextures &&) = delete;

        [[nodiscard]] const vkh::ImageContext &getAlbedo() const { return albedo; }
        [[nodiscard]] const vkh::ImageContext &getSurface() const { return surface; }

        static MaterialTextures &get();

    private:
        /** Array picture of BC7 blocks with their mip levels (MaterialSet), ready to be sampled. */
        vkh::ImageContext upload(vkh::CommandPool &commandPool, VkFormat format, const MaterialSet &set,
                                 const std::vector<std::byte> &blocks) const;
    };
} // namespace merutilm::biome
