//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#include "MaterialTextures.hpp"

#include <stdexcept>
#include <vector>

#include <vulkan-helper/util/BufferImageContextUtils.hpp>
#include <vulkan-helper/util/ExecutableUtils.hpp>

namespace merutilm::biome {

    MaterialTextures *MaterialTextures::current = nullptr;

    MaterialTextures::MaterialTextures(vkh::Engine &engine, vkh::WindowContext &wc) :
        core(engine.getCore()) {
        const MaterialSet set = MaterialSet::load(vkh::ExecutableUtils::getExecutableDirectory() / ".." / "res" / "materials.bin");
        std::vector<VkDeviceSize> levels;
        for (uint32_t level = 0; level < set.levels; ++level) levels.push_back(set.offsetOf(level, 0));
        const auto upload = [&](const VkFormat format, const std::vector<std::byte> &blocks) {
            return vkh::BufferImageContextUtils::imageFromLevels(core, wc.getCommandPool(), format, set.size, set.size, set.layers, blocks, levels);
        };
        albedo = upload(VK_FORMAT_BC7_SRGB_BLOCK, set.albedo);
        surface = upload(VK_FORMAT_BC7_UNORM_BLOCK, set.surface);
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
