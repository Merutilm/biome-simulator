//
// Created by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#include "WorldMap.hpp"

#include <algorithm>

#include <imgui_impl_vulkan.h>
#include "SurfaceCache.hpp"
#include "vulkan/SurfaceComputePipelines.hpp"

namespace merutilm::biome {

    WorldMap::WorldMap(vkh::Engine &engine, vkh::WindowContext &wc) : engine(engine), waterNet(engine, wc, 7) {
        image = vkh::ImageContext::createContext(engine.getCore(),
                                                 {.imageType = VK_IMAGE_TYPE_2D,
                                                  .imageViewType = VK_IMAGE_VIEW_TYPE_2D,
                                                  .imageFormat = VK_FORMAT_R8G8B8A8_UNORM,
                                                  .extent = {WIDTH, HEIGHT, 1},
                                                  .useMipmap = false,
                                                  .arrayLayers = 1,
                                                  .samples = VK_SAMPLE_COUNT_1_BIT,
                                                  .imageTiling = VK_IMAGE_TILING_OPTIMAL,
                                                  .usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                                  .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                                  .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});
    }

    WorldMap::~WorldMap() { vkh::ImageContext::destroyContext(engine.getCore(), image); }

    void WorldMap::setView(const MapView &view, const glm::dvec2 window, const uint32_t seed) {
        const double pixelsPerTexel = std::max({window.x / WIDTH, window.y / HEIGHT, 1e-3});
        const glm::dvec2 corner = view.centre - window * 0.5 * view.metresPerPixel;
        wanted = {.corner = glm::vec2(corner),
                  .texel = static_cast<float>(view.metresPerPixel * pixelsPerTexel),
                  .seed = seed,
                  .size = glm::min(glm::ivec2(glm::ceil(window / pixelsPerTexel)), glm::ivec2(WIDTH, HEIGHT))};
        stale = waterNet.follow(glm::vec2(view.centre), seed, false) || stale;
    }

    void WorldMap::cmdUpdate(const VkCommandBuffer cbh, const uint32_t frameIndex, CPCWorldMap &pass) {
        if (filled && !stale && wanted == drawn) return;
        SurfaceCache::cmdTransition(cbh, image, 1, true, filled);
        pass.setArea(wanted);
        pass.cmdRender(cbh, frameIndex, {});
        SurfaceCache::cmdTransition(cbh, image, 1, false, true);
        drawn = wanted;
        filled = true;
        stale = false;
    }

    VkDescriptorSet WorldMap::getTexture() {
        if (texture == VK_NULL_HANDLE) {
            texture = ImGui_ImplVulkan_AddTexture(image.imageView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        return texture;
    }
} // namespace merutilm::biome
