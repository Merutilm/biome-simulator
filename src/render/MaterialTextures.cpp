//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#include "MaterialTextures.hpp"

#include <cstring>
#include <stdexcept>

#include <vulkan-helper/util/BarrierUtils.hpp>
#include <vulkan-helper/util/ExecutableUtils.hpp>
#include <vulkan-helper/engine/executor/ScopedNewCommandBufferExecutor.hpp>

namespace merutilm::biome {

    MaterialTextures *MaterialTextures::current = nullptr;

    MaterialTextures::MaterialTextures(vkh::Engine &engine, vkh::WindowContext &wc) :
        core(engine.getCore()) {
        const MaterialSet set = MaterialSet::load(vkh::ExecutableUtils::getExecutableDirectory() / ".." / "res" / "materials.bin");
        albedo = upload(wc.getCommandPool(), VK_FORMAT_BC7_SRGB_BLOCK, set, set.albedo);
        surface = upload(wc.getCommandPool(), VK_FORMAT_BC7_UNORM_BLOCK, set, set.surface);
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

    vkh::ImageContext MaterialTextures::upload(vkh::CommandPool &commandPool, const VkFormat format, const MaterialSet &set,
                                               const std::vector<std::byte> &blocks) const {
        auto staging = vkh::BufferContext::createContext(
                core, {.size = blocks.size(),
                       .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                       .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT});
        vkh::BufferContext::mapMemory(core, staging);
        std::memcpy(staging.mappedMemory, blocks.data(), blocks.size());
        vkh::BufferContext::unmapMemory(core, staging);
        const vkh::ImageContext image = vkh::ImageContext::createContext(
                core, {.imageType = VK_IMAGE_TYPE_2D,
                       .imageViewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY,
                       .imageFormat = format,
                       .extent = {set.size, set.size, 1},
                       .useMipmap = true,
                       .arrayLayers = set.layers,
                       .samples = VK_SAMPLE_COUNT_1_BIT,
                       .imageTiling = VK_IMAGE_TILING_OPTIMAL,
                       .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                       .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                       .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});
        std::vector<VkBufferImageCopy> regions;
        for (uint32_t level = 0; level < set.levels; ++level) {
            regions.push_back({.bufferOffset = set.offsetOf(level, 0),
                               .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, set.layers},
                               .imageExtent = {set.size >> level, set.size >> level, 1}});
        }
        {
            const vkh::ScopedNewCommandBufferExecutor executor(core, commandPool);
            const VkCommandBuffer cbh = executor.getCommandBuffer().getCommandBufferHandle();
            vkh::BarrierUtils::cmdImageMemoryBarrier(
                    cbh, image.image, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, image.aspect, 0, set.levels, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT, set.layers);
            vkCmdCopyBufferToImage(cbh, staging.buffer, image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                   static_cast<uint32_t>(regions.size()), regions.data());
            vkh::BarrierUtils::cmdImageMemoryBarrier(
                    cbh, image.image, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, image.aspect, 0,
                    set.levels, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, set.layers);
        }
        vkh::BufferContext::destroyContext(core, staging);
        return image;
    }
} // namespace merutilm::biome
