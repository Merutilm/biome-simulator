//
// Created by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "WorldMap.hpp"

#include <algorithm>
#include <stdexcept>

#include <imgui_impl_vulkan.h>
#include "SurfaceCache.hpp"
#include "vulkan/SurfaceComputePipelines.hpp"

namespace merutilm::biome {

    WorldMap::WorldMap(vkh::Engine &engine, vkh::WindowContext &wc) :
        engine(engine), waterNet(engine, wc, 7, true), coarse({0, 2 * SIDE.y * MapLayer::TILE}, COARSE_SIDE), last({0, 0}, SIDE),
        current({0, SIDE.y * MapLayer::TILE}, SIDE) {
        image = createPicture({WIDTH, HEIGHT, 1});
        opaque = createOpaqueView();
        clouds = createPicture({static_cast<uint32_t>(CLOUD_SIZE.x), static_cast<uint32_t>(CLOUD_SIZE.y), 1});
    }

    WorldMap::~WorldMap() {
        vkh::ImageContext::destroyContext(engine.getCore(), clouds);
        vkDestroyImageView(engine.getCore().getLogicalDevice().getLogicalDeviceHandle(), opaque, nullptr);
        vkh::ImageContext::destroyContext(engine.getCore(), image);
    }

    vkh::ImageContext WorldMap::createPicture(const VkExtent3D extent) const {
        return vkh::ImageContext::createContext(engine.getCore(),
                                                {.imageType = VK_IMAGE_TYPE_2D,
                                                 .imageViewType = VK_IMAGE_VIEW_TYPE_2D,
                                                 .imageFormat = VK_FORMAT_R8G8B8A8_UNORM,
                                                 .extent = extent,
                                                 .useMipmap = false,
                                                 .arrayLayers = 1,
                                                 .samples = VK_SAMPLE_COUNT_1_BIT,
                                                 .imageTiling = VK_IMAGE_TILING_OPTIMAL,
                                                 .usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                                 .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                                 .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});
    }

    VkImageView WorldMap::createOpaqueView() const {
        const VkImageViewCreateInfo info = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                            .image = image.image,
                                            .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                            .format = image.imageFormat,
                                            .components = {.a = VK_COMPONENT_SWIZZLE_ONE},
                                            .subresourceRange = {.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT, .levelCount = 1, .layerCount = 1}};
        VkImageView view = VK_NULL_HANDLE;
        if (vkCreateImageView(engine.getCore().getLogicalDevice().getLogicalDeviceHandle(), &info, nullptr, &view) != VK_SUCCESS) {
            throw std::runtime_error("Failed to create the view of the map");
        }
        return view;
    }

    void WorldMap::setView(const MapView &view, const glm::dvec2 window, const uint32_t seed, const MapContent &content) {
        adaptToSpeed();

        // m
        const double fitting = view.metresPerPixel * std::max({window.x / (MapLayer::TILE * (SIDE.x - 2)), window.y / 1200.0, 1.0});
        const double texel = content.passages ? std::max(fitting, FINEST_PASSAGES) : fitting;

        // the texels lie on the pixels; magnified ones would make the map move in jumps
        const double grid = texel == fitting ? texel : view.metresPerPixel;
        area = {.corner = glm::round((view.centre - window * 0.5 * view.metresPerPixel) / grid) * grid,
                .window = window,
                .metresPerPixel = view.metresPerPixel};
        if (texel <= DrainageBuffer::MAP_DETAIL && waterNet.follow(glm::vec2(view.centre), seed, false)) ++netVersion;

        // not drawn yet, as after a resize of the window
        if (!planned.empty()) return;

        // while the scale or the level keeps changing, the last finished map stays
        const bool changed = texel != current.getTexel() || content != current.getContent();
        if (changed && current.complete()) std::swap(last, current);
        current.prepare(texel, seed, content);
        coarse.prepare(texel * COARSE_STEP, seed, content);

        // but not the other map
        const bool alike = last.getContent().passages == content.passages;
        last.prepare(last.getTexel(), seed, alike ? last.getContent() : content);
        coarse.cover(area);
        current.cover(area);

        // on a coarse map the caves would be nothing but dots
        if (!content.passages) coarse.plan(static_cast<size_t>(COARSE_SIDE.x * COARSE_SIDE.y), texel, waterNet, netVersion, planned);
        current.plan(tilesPerFrame, texel, waterNet, netVersion, planned);
    }

    void WorldMap::cmdUpdate(const VkCommandBuffer cbh, const uint32_t frameIndex, CPCWorldMap &pass) {
        waterNet.cmdUpload(cbh);
        if (planned.empty()) return;
        SurfaceCache::cmdTransition(cbh, image, 1, true, filled);
        for (const WorldMapPush &tile: planned) {
            pass.setTile(tile);
            pass.cmdRender(cbh, frameIndex, {});
        }
        SurfaceCache::cmdTransition(cbh, image, 1, false, true);
        planned.clear();
        filled = true;
    }

    void WorldMap::setClouds(const bool visible, const float time, const float storm) {
        cloudy = visible;
        sky = {.corner = {}, .texel = 0, .seed = current.getSeed(), .time = time, .storm = storm};
    }

    void WorldMap::cmdUpdateClouds(const VkCommandBuffer cbh, const uint32_t frameIndex, CPCMapClouds &pass) {
        if (!cloudy || shown.window.x <= 0) return;
        sky.corner = glm::vec2(shown.corner);
        sky.texel = static_cast<float>(cloudStep() * shown.metresPerPixel);
        SurfaceCache::cmdTransition(cbh, clouds, 1, true, cloudsFilled);
        pass.setSky(sky, CLOUD_SIZE);
        pass.cmdRender(cbh, frameIndex, {});
        SurfaceCache::cmdTransition(cbh, clouds, 1, false, true);
        cloudsFilled = true;
    }

    MapClouds WorldMap::getClouds() {
        if (cloudTexture == VK_NULL_HANDLE) {
            cloudTexture = ImGui_ImplVulkan_AddTexture(clouds.imageView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }

        // in the first frame there is no picture yet
        return {.picture = cloudTexture, .uv = glm::vec2(shown.window / cloudStep() / glm::dvec2(CLOUD_SIZE)), .visible = cloudy && cloudsFilled};
    }

    void WorldMap::adaptToSpeed() {
        const auto now = std::chrono::steady_clock::now();
        const bool slow = std::chrono::duration<double>(now - lastFrame).count() > SLOW_FRAME;
        lastFrame = now;
        tilesPerFrame = slow ? std::max(tilesPerFrame / 2, MIN_TILES) : std::min(tilesPerFrame + 2, MAX_TILES);
    }

    std::vector<MapQuad> WorldMap::getQuads() {
        shown = area;
        constexpr glm::vec2 PICTURE = {WIDTH, HEIGHT};
        std::vector<MapQuad> quads;
        if (!current.complete()) {
            coarse.appendQuads(area, PICTURE, quads);
            const double scaling = last.getTexel() / current.getTexel();
            if (scaling >= MIN_SCALING && scaling <= MAX_SCALING) last.appendQuads(area, PICTURE, quads);
        }
        current.appendQuads(area, PICTURE, quads);
        return quads;
    }

    VkDescriptorSet WorldMap::getTexture() {
        if (texture == VK_NULL_HANDLE) {
            texture = ImGui_ImplVulkan_AddTexture(opaque, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        return texture;
    }

    VkDescriptorSet WorldMap::getSummits() {
        if (summits == VK_NULL_HANDLE) {
            summits = ImGui_ImplVulkan_AddTexture(image.imageView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        return summits;
    }
} // namespace merutilm::biome
