//
// Created by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <cstdint>
#include <vulkan-helper/engine/configurator/ComputePipelineConfigurator.hpp>
#include "ScenePipelines.hpp"
#include "render/WorldMap.hpp"

namespace merutilm::biome {

    /** surface_cache.comp push constants: a rectangle of texels of one level. */
    struct SurfaceFillPush {
        glm::ivec2 first; // world texel of its corner
        glm::ivec2 size;
        int32_t level;
        uint32_t seed;
    };

    /** surface_cache.comp: fills a rectangle of the surface cache. Bindings: 0 heights, 1 climate (storage images), 2 DrainageBuffer. */
    class CPCSurfaceFill final : public vkh::ComputePipelineConfigurator {
        std::unique_ptr<vkh::PushConstant> push = nullptr;

    public:
        static constexpr uint32_t SET_OUTPUTS = 0;
        static constexpr uint32_t PUSH_RECTANGLE = 0;

        CPCSurfaceFill(vkh::Engine &engine, vkh::WindowContext &wc) :
            ComputePipelineConfigurator(engine, wc, "surface_cache.comp") {}

        void updateQueue(vkh::DescriptorUpdateQueue &, uint32_t) override {}

        void pipelineInitialized() override {}

        void renderContextRefreshed() override {}

        /** Writes the descriptors (the images of the cache and the buffer never change). */
        void bindImages(const vkh::BufferContext &waterNet);

        void setRectangle(const SurfaceFillPush &rectangle);

    protected:
        void configurePushConstant(vkh::PipelineLayoutManager &manager) override;

        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;
    };

    /** cloud_shadow.comp: rows of both levels of the cloud shadow. Bindings: 0-2 surface cache, 3 cloud shadow (storage), 4 VolcanicSmoke. */
    class CPCCloudShadow final : public vkh::ComputePipelineConfigurator {
        std::unique_ptr<vkh::PushConstant> scenePush = nullptr;

    public:
        static constexpr uint32_t SET_INPUTS = 0;
        static constexpr uint32_t PUSH_SCENE = 0;

        CPCCloudShadow(vkh::Engine &engine, vkh::WindowContext &wc) :
            ComputePipelineConfigurator(engine, wc, "cloud_shadow.comp") {}

        void updateQueue(vkh::DescriptorUpdateQueue &, uint32_t) override {}

        void pipelineInitialized() override {}

        void renderContextRefreshed() override {}

        /** Writes the descriptors (the images of the cache never change). */
        void bindImages();

        /** count: a multiple of 8. */
        void setRows(ScenePush scene, int32_t first, int32_t count);

    protected:
        void configurePushConstant(vkh::PipelineLayoutManager &manager) override;

        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;
    };

    /** world_map.comp or cave_map.comp: draws the map. Bindings: 0 its picture (storage image), 1 DrainageBuffer. */
    class CPCWorldMap : public vkh::ComputePipelineConfigurator {
        std::unique_ptr<vkh::PushConstant> push = nullptr;

    public:
        static constexpr uint32_t SET_OUTPUT = 0;
        static constexpr uint32_t PUSH_AREA = 0;

        CPCWorldMap(vkh::Engine &engine, vkh::WindowContext &wc) :
            CPCWorldMap(engine, wc, "world_map.comp") {}

        void updateQueue(vkh::DescriptorUpdateQueue &, uint32_t) override {}

        void pipelineInitialized() override {}

        void renderContextRefreshed() override {}

        void bindImage(const vkh::ImageContext &picture, const vkh::BufferContext &waterNet);

        void setTile(const WorldMapPush &tile);

    protected:
        CPCWorldMap(vkh::Engine &engine, vkh::WindowContext &wc, const std::string &shader) :
            ComputePipelineConfigurator(engine, wc, shader) {}

        void configurePushConstant(vkh::PipelineLayoutManager &manager) override;

        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;
    };

    /** The map of the caves. */
    class CPCCaveMap final : public CPCWorldMap {
    public:
        CPCCaveMap(vkh::Engine &engine, vkh::WindowContext &wc) :
            CPCWorldMap(engine, wc, "cave_map.comp") {}
    };

    /** map_clouds.comp: the clouds over the map. Binding 0: their picture (storage image). */
    class CPCMapClouds final : public vkh::ComputePipelineConfigurator {
        std::unique_ptr<vkh::PushConstant> push = nullptr;

    public:
        static constexpr uint32_t SET_OUTPUT = 0;
        static constexpr uint32_t PUSH_SKY = 0;

        CPCMapClouds(vkh::Engine &engine, vkh::WindowContext &wc) :
            ComputePipelineConfigurator(engine, wc, "map_clouds.comp") {}

        void updateQueue(vkh::DescriptorUpdateQueue &, uint32_t) override {}

        void pipelineInitialized() override {}

        void renderContextRefreshed() override {}

        void bindImage(const vkh::ImageContext &picture, const vkh::BufferContext &waterNet);

        /** size: texels of the picture */
        void setSky(const MapCloudsPush &sky, glm::ivec2 size);

    protected:
        void configurePushConstant(vkh::PipelineLayoutManager &manager) override;

        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;
    };
} // namespace merutilm::biome
