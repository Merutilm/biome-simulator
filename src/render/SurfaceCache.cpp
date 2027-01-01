//
// Created by Claude Opus 5.6 on 2026-12-26.
//

#include "SurfaceCache.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <stdexcept>

#include <vulkan-helper/engine/executor/ScopedPipelineBarrierRecorder.hpp>
#include <vulkan-helper/engine/repo/GlobalSamplerRepo.hpp>
#include "vulkan/SurfaceComputePipelines.hpp"

namespace merutilm::biome {

    SurfaceCache *SurfaceCache::current = nullptr;

    SurfaceCache::SurfaceCache(vkh::Engine &engine) : engine(engine) {
        const auto create = [&engine](const VkFormat format, const uint32_t layers) {
            return vkh::ImageContext::createContext(
                    engine.getCore(), {.imageType = VK_IMAGE_TYPE_2D,
                           .imageViewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY,
                           .imageFormat = format,
                           .extent = {SIZE, SIZE, 1},
                           .useMipmap = false,
                           .arrayLayers = layers,
                           .samples = VK_SAMPLE_COUNT_1_BIT,
                           .imageTiling = VK_IMAGE_TILING_OPTIMAL,
                           .usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                           .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                           .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});
        };
        heights = create(VK_FORMAT_R32_SFLOAT, HEIGHT_LAYERS);
        climate = create(VK_FORMAT_R16G16B16A16_SFLOAT, CLIMATE_LAYERS);
        cloudShadow = create(VK_FORMAT_R32_SFLOAT, SHADOW_LAYERS);
        current = this;
    }

    SurfaceCache::~SurfaceCache() {
        for (const vkh::ImageContext &image: {heights, climate, cloudShadow}) vkh::ImageContext::destroyContext(engine.getCore(), image);
        if (current == this) current = nullptr;
    }

    SurfaceCache &SurfaceCache::get() {
        if (current == nullptr) throw std::runtime_error("SurfaceCache not created");
        return *current;
    }

    void SurfaceCache::appendInputs(vkh::DescriptorManager &manager, const uint32_t base,
                                    const VkShaderStageFlags stages, const bool writesShadow) const {
        vkh::Sampler &sampler = engine.getGlobalRepositories().getRepository<vkh::GlobalSamplerRepo>()->pick(
                VkSamplerCreateInfo{.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                                    .magFilter = VK_FILTER_LINEAR,
                                    .minFilter = VK_FILTER_LINEAR,
                                    .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
                                    .addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT,
                                    .addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT,
                                    .addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT,
                                    .maxAnisotropy = 1,
                                    .compareOp = VK_COMPARE_OP_ALWAYS});
        uint32_t binding = base;
        for (const vkh::ImageContext *image: {&heights, &climate, &cloudShadow}) {
            auto input = std::make_unique<vkh::CombinedImageSampler>(
                    engine.getCore(), sampler, false,
                    writesShadow && image == &cloudShadow ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            input->setImageContext(*image);
            manager.appendCombinedImgSampler(binding++, stages, std::move(input));
        }
    }

    void SurfaceCache::cmdUpdate(const VkCommandBuffer cbh, const uint32_t frameIndex, const ScenePush &scene, const calc::FloodField &field,
                                 CPCSurfaceFill &fill, CPCFlood &floods, CPCCloudShadow &clouds) {
        cmdFillLevels(cbh, frameIndex, scene, field, fill, floods);
        cmdUpdateClouds(cbh, frameIndex, scene, clouds); // reads the humidity of the levels
    }

    void SurfaceCache::cmdFillLevels(const VkCommandBuffer cbh, const uint32_t frameIndex, const ScenePush &scene, const calc::FloodField &field,
                                     CPCSurfaceFill &fill, CPCFlood &floods) {
        const uint32_t worldSeed = seedOf(scene);
        const bool initialized = filled;
        const bool all = !filled || seed != worldSeed;
        const glm::ivec2 camera = glm::ivec2(scene.cameraChunk.x, scene.cameraChunk.z) * 64 +
                                  glm::ivec2(glm::floor(glm::vec2(scene.cameraFrac.x, scene.cameraFrac.z)));
        std::vector<SurfaceFillPush> rectangles;
        for (int32_t level = 0; level < LEVELS; ++level) {
            const glm::ivec2 origin = glm::ivec2(camera.x >> level, camera.y >> level) - SIZE / 2;
            const glm::ivec2 moved = origin - origins[level];
            origins[level] = origin;
            const auto add = [&](const glm::ivec2 first, const glm::ivec2 size) {
                rectangles.push_back({.first = first, .size = size, .level = level, .seed = worldSeed});
            };
            if (all || std::abs(moved.x) >= SIZE || std::abs(moved.y) >= SIZE) {
                add(origin, glm::ivec2(SIZE));
            } else {
                // the columns and the rows on the side the camera moves to
                if (moved.x != 0) {
                    add({moved.x > 0 ? origin.x + SIZE - moved.x : origin.x, origin.y}, {std::abs(moved.x), SIZE});
                }
                if (moved.y != 0) {
                    add({origin.x, moved.y > 0 ? origin.y + SIZE - moved.y : origin.y}, {SIZE, std::abs(moved.y)});
                }
            }
        }
        filled = true;
        seed = worldSeed;
        const std::vector<SurfaceFillPush> flooded = floodRectangles(rectangles, field, glm::vec2(camera));
        if (rectangles.empty() && flooded.empty()) return;
        cmdTransition(cbh, heights, HEIGHT_LAYERS, true, initialized);
        cmdTransition(cbh, climate, CLIMATE_LAYERS, true, initialized);
        for (const SurfaceFillPush &rectangle: rectangles) {
            fill.setRectangle(rectangle);
            fill.cmdRender(cbh, frameIndex, {});
        }
        if (!rectangles.empty() && !flooded.empty()) {
            vkh::ScopedPipelineBarrierRecorder barrier(cbh);
            barrier.cmdMemoryBarrier({.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                                      .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
                                      .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT},
                                     VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        }
        for (const SurfaceFillPush &rectangle: flooded) {
            floods.setRectangle(rectangle, field);
            floods.cmdRender(cbh, frameIndex, {});
        }
        cmdTransition(cbh, heights, HEIGHT_LAYERS, false, true);
        cmdTransition(cbh, climate, CLIMATE_LAYERS, false, true);
    }

    std::vector<SurfaceFillPush> SurfaceCache::floodRectangles(const std::vector<SurfaceFillPush> &filled, const calc::FloodField &field, const glm::vec2 camera) {
        // frames in which every row gets its turn
        constexpr int32_t TURNS = SIZE / FLOOD_ROWS_FAR;

        // of the greatest flood: more in one frame is another weather, the whole land at once
        constexpr float JUMPED = 0.01f;
        const glm::vec2 change = glm::abs(field.at(camera) - flood.at(camera));
        flood = field;
        if (!field.dry()) floodLeft = TURNS;
        if (floodLeft == 0) return {};
        --floodLeft;
        floodTurn = (floodTurn + 1) % TURNS;
        const bool all = std::max(change.x, change.y) > JUMPED;
        std::vector<SurfaceFillPush> rectangles;
        if (!all) std::ranges::copy_if(filled, std::back_inserter(rectangles), [](const SurfaceFillPush &rectangle) { return rectangle.level < FLOOD_LEVELS; });
        for (int32_t level = 0; level < FLOOD_LEVELS; ++level) {
            const int32_t rows = all ? SIZE : level == 0 ? FLOOD_ROWS : FLOOD_ROWS_FAR;
            rectangles.push_back({.first = origins[level] + glm::ivec2(0, all ? 0 : floodTurn * rows % SIZE), .size = {SIZE, rows}, .level = level, .seed = seed});
        }
        return rectangles;
    }

    void SurfaceCache::cmdUpdateClouds(const VkCommandBuffer cbh, const uint32_t frameIndex, const ScenePush &scene,
                                       CPCCloudShadow &clouds) {
        const uint32_t flags = static_cast<uint32_t>(scene.params.z) & RENDER_NO_CLOUDS;
        const glm::vec3 sun = glm::normalize(glm::vec3(scene.sunDir));
        const glm::vec3 camera = glm::vec3(glm::ivec3(scene.cameraChunk)) * 64.0f + glm::vec3(scene.cameraFrac);
        const float time = scene.cameraFrac.w;
        // a teleport, another hour: the whole map at once. -0.145: the moon takes over (nightFactor)
        const bool all = !cloudFilled || flags != cloudFlags || glm::distance(camera, cloudCamera) > 200.0f ||
                         glm::distance(sun, cloudSun) > 0.002f || (sun.y < -0.145f) != (cloudSun.y < -0.145f) ||
                         std::abs(time - cloudTime) > 1.0f;
        cloudFlags = flags;
        cloudCamera = camera;
        cloudSun = sun;
        cloudTime = time;
        cmdTransition(cbh, cloudShadow, SHADOW_LAYERS, true, cloudFilled);
        clouds.setRows(scene, all ? 0 : cloudRow, all ? SIZE : CLOUD_ROWS);
        clouds.cmdRender(cbh, frameIndex, {});
        cmdTransition(cbh, cloudShadow, SHADOW_LAYERS, false, true);
        cloudRow = (cloudRow + CLOUD_ROWS) % SIZE;
        cloudFilled = true;
    }

    void SurfaceCache::cmdTransition(const VkCommandBuffer cbh, const vkh::ImageContext &image, const uint32_t layers,
                                     const bool writable, const bool initialized) {
        constexpr VkPipelineStageFlags READERS = VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                                                 VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
        const VkImageLayout from = !initialized ? VK_IMAGE_LAYOUT_UNDEFINED
                                   : writable   ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                                                : VK_IMAGE_LAYOUT_GENERAL;

        // the writing passes may read, too: flood.comp
        vkh::ScopedPipelineBarrierRecorder barrier(cbh);
        barrier.cmdImageMemoryBarrier(image.image, writable ? 0 : VK_ACCESS_SHADER_WRITE_BIT,
                                      writable ? VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT : VK_ACCESS_SHADER_READ_BIT, from,
                                      writable ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                      VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                                      writable ? READERS : VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                      writable ? VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT : READERS, layers);
    }
} // namespace merutilm::biome
