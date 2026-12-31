//
// Created by Claude Opus 5.6 on 2026-12-26.
//

#pragma once
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <vulkan-helper/engine/Engine.hpp>
#include <vulkan-helper/engine/context/ImageContext.hpp>
#include <vulkan-helper/engine/manage/DescriptorManager.hpp>

namespace vkh = merutilm::vkh;

namespace merutilm::biome {

    class CPCSurfaceFill;
    class CPCCloudShadow;
    struct ScenePush;

    /**
     * The 2D fields of the world (base height, water, climate) and the shadow of the clouds in textures around the
     * camera (surface_cache.glsl), SURFACE_CACHE_DESIGN.md. World-anchored, toroidally addressed: when the camera moves,
     * only the texels that come into reach are computed. The shadow of the clouds and the rain drift: a band of rows per frame.
     * Created before the scene pipelines (their descriptors sample it).
     */
    class SurfaceCache {
    public:
        static constexpr int32_t SIZE = 512;  // SURFACE_SIZE
        static constexpr int32_t LEVELS = 11; // SURFACE_LEVELS: texels of 1, 2, 4 .. 1024 m
        static constexpr uint32_t CLOUD_LEVELS = 2;

        // layers behind the cloud shadow: wetness of the ground and rain, texels of RAIN_TEXEL (surface_cache.glsl)
        static constexpr uint32_t RAIN_LAYERS = 2;

        // FAR_SHADOW_LAYER: the shadow of the mountains beyond the chunks
        static constexpr uint32_t FAR_SHADOW_LAYERS = 1;

        // RAIN_VEIL_LAYER: how dense the rain hangs under the clouds, texels of RAIN_VEIL_TEXEL
        static constexpr uint32_t RAIN_VEIL_LAYERS = 1;

        // STORM_LAYER: how bad the weather is, texels of RAIN_VEIL_TEXEL
        static constexpr uint32_t STORM_LAYERS = 1;
        static constexpr uint32_t SHADOW_LAYERS = CLOUD_LEVELS + RAIN_LAYERS + FAR_SHADOW_LAYERS + RAIN_VEIL_LAYERS + STORM_LAYERS;
        static constexpr int32_t CLOUD_ROWS = 32; // rows of the cloud shadow per frame

    private:
        vkh::Engine &engine;
        vkh::ImageContext heights{};

        // LEVELS layers of the climate, as many of the biome zones and of the rivers, and the paths of the animals
        static constexpr uint32_t CLIMATE_LAYERS = 3 * LEVELS + 1;
        vkh::ImageContext climate{};
        vkh::ImageContext cloudShadow{};
        std::array<glm::ivec2, LEVELS> origins = {}; // world texel of the corner of each level
        bool filled = false;
        uint32_t seed = 0;
        int32_t cloudRow = 0;
        bool cloudFilled = false;
        glm::vec3 cloudSun = {0, 1, 0}; // state of the last cloud update
        glm::vec3 cloudCamera = {0, 0, 0};
        uint32_t cloudFlags = 0;
        float cloudTime = 0;
        static SurfaceCache *current;

    public:
        explicit SurfaceCache(vkh::Engine &engine);

        ~SurfaceCache();

        SurfaceCache(const SurfaceCache &) = delete;
        SurfaceCache &operator=(const SurfaceCache &) = delete;
        SurfaceCache(SurfaceCache &&) = delete;
        SurfaceCache &operator=(SurfaceCache &&) = delete;

        [[nodiscard]] const vkh::ImageContext &getHeights() const { return heights; }
        [[nodiscard]] const vkh::ImageContext &getClimate() const { return climate; }
        [[nodiscard]] const vkh::ImageContext &getCloudShadow() const { return cloudShadow; }

        /** Records what the camera of this frame needs, with the barriers around it. */
        void cmdUpdate(VkCommandBuffer cbh, uint32_t frameIndex, const ScenePush &scene, CPCSurfaceFill &fill,
                       CPCCloudShadow &clouds);

        /** Bindings base .. base + 2: heights, climate, cloud shadow (SURFACE_BINDING in the shaders). */
        void appendInputs(vkh::DescriptorManager &manager, uint32_t base, VkShaderStageFlags stages) const;

        static SurfaceCache &get();

        /** Barrier of an image between compute writes and shader reads; initialized: false drops the old contents. */
        static void cmdTransition(VkCommandBuffer cbh, const vkh::ImageContext &image, uint32_t layers, bool writable,
                                  bool initialized);

    private:
        void cmdFillLevels(VkCommandBuffer cbh, uint32_t frameIndex, const ScenePush &scene, CPCSurfaceFill &fill);

        void cmdUpdateClouds(VkCommandBuffer cbh, uint32_t frameIndex, const ScenePush &scene, CPCCloudShadow &clouds);
    };
} // namespace merutilm::biome
