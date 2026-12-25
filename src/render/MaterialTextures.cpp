//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-26.
//

#include "MaterialTextures.hpp"

#include <stdexcept>

#include <vulkan-helper/util/BufferImageContextUtils.hpp>

namespace merutilm::biome {

    MaterialTextures *MaterialTextures::current = nullptr;

    MaterialTextures::MaterialTextures(vkh::Engine &engine, vkh::WindowContext &wc, const uint32_t size) :
        core(engine.getCore()) {
        const MaterialBake bake = bakeMaterials(size);
        albedo = vkh::BufferImageContextUtils::imageFromByteColorArray(
                core, wc.getCommandPool(), VK_FORMAT_R8G8B8A8_SRGB, size, size, bake.layers, 4, 8, true, bake.albedo.data());
        surface = vkh::BufferImageContextUtils::imageFromByteColorArray(
                core, wc.getCommandPool(), VK_FORMAT_R8G8B8A8_UNORM, size, size, bake.layers, 4, 8, true,
                bake.surface.data());
        current = this;
    }

    MaterialTextures::~MaterialTextures() {
        vkh::ImageContext::destroyContext(core, albedo);
        vkh::ImageContext::destroyContext(core, surface);
        if (current == this) current = nullptr;
    }

    MaterialTextures &MaterialTextures::get() {
        if (current == nullptr) throw std::runtime_error("MaterialTextures not created");
        return *current;
    }
} // namespace merutilm::biome
