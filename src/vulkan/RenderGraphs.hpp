//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-26.
//

#pragma once
#include <vulkan-helper/engine/graphics/RenderPassGraphGenerator.hpp>
#include "ScenePipelines.hpp"

namespace merutilm::biome {

    /**
     * Internal-resolution HDR scene in one subpass, color (RGBA16F) + flow (RG16F) + depth (D32): depth prepass of the terrain, the
     * vegetation and the grass, then the shading. The methods below give both passes the same data.
     */
    struct RenderGraphScene final : vkh::RenderPassGraphGenerator {
        vkh::RenderPassAttachment *colorAttachment = nullptr;

        // MF_FLOW
        vkh::RenderPassAttachment *flowAttachment = nullptr;
        vkh::RenderPassAttachment *depthAttachment = nullptr;
        GPCTerrainDepth *terrainDepth = nullptr;
        GPCVegetationDepth *vegetationDepth = nullptr;
        GPCCushionDepth *cushionDepth = nullptr;
        GPCGrassDepth *grassDepth = nullptr;
        GPCTerrain *terrain = nullptr;
        GPCSky *sky = nullptr;
        GPCWater *water = nullptr;
        GPCFallingWater *fallingWater = nullptr;
        GPCWisps *wisps = nullptr;
        GPCLava *lava = nullptr;
        GPCVegetation *vegetation = nullptr;
        GPCVegetationOpaque *vegetationOpaque = nullptr;
        GPCFarTrees *farTrees = nullptr;
        GPCFarTerrain *farTerrain = nullptr;
        GPCGrass *grass = nullptr;
        GPCFallingLeaves *fallingLeaves = nullptr;
        GPCAnimals *animals = nullptr;
        GPCMammals *mammals = nullptr;
        GPCLightning *lightning = nullptr;
        GPCParticles *particles = nullptr;

        template<typename F>
            requires std::is_invocable_r_v<vkh::MultiframeImageContext, F>
        explicit RenderGraphScene(vkh::Engine &engine, vkh::WindowContext &wc, F &&swapchainImageContextGetter) :
            RenderPassGraphGenerator(engine, wc, std::forward<F>(swapchainImageContextGetter)) {}

        /** Sets the push constant of every pipeline of the scene. */
        void setScene(const ScenePush &push) const;

        /** GPCTerrain::bindBuffers for both passes. */
        void bindTerrain(const vkh::BufferContext &vertexPool, const vkh::BufferContext &indexPool,
                         const vkh::BufferContext &chunkTable,
                         const std::vector<VkAccelerationStructureKHR> &tlas) const;

        /** GPCVegetation::bindBuffers for both passes. */
        void bindVegetation(const vkh::BufferContext &vertices, const vkh::BufferContext &indices,
                            const vkh::BufferContext &instances,
                            const std::vector<VkAccelerationStructureKHR> &tlas) const;

        /** GPCGrass::bindBuffers for both passes. */
        void bindGrass(const vkh::BufferContext &variants, const vkh::BufferContext &tufts,
                       const vkh::BufferContext &slotChunks, const vkh::BufferContext &visible,
                       const vkh::BufferContext &commandBuffer,
                       const std::vector<VkAccelerationStructureKHR> &tlas) const;

        void setTerrainDraws(const vkh::BufferContext &buffer, VkDeviceSize offset, uint32_t count) const;

        /** cushions: of snow, they have a depth pass of their own. */
        void setVegetationDraws(std::vector<GPCVegetation::Draw> draws, std::vector<GPCVegetation::Draw> opaqueDraws,
                                std::vector<GPCVegetation::Draw> cushions) const;

        void setGrassCommandOffset(VkDeviceSize offset) const;

    protected:
        void configureAttachments() override;

        void configurePipelines() override;
    };

    /** Quarter-resolution light shaft pass (single fullscreen triangle). */
    struct RenderGraphVolumetric final : vkh::RenderPassGraphGenerator {
        vkh::RenderPassAttachment *colorAttachment = nullptr;
        GPCVolumetric *volumetric = nullptr;

        template<typename F>
            requires std::is_invocable_r_v<vkh::MultiframeImageContext, F>
        explicit RenderGraphVolumetric(vkh::Engine &engine, vkh::WindowContext &wc, F &&swapchainImageContextGetter) :
            RenderPassGraphGenerator(engine, wc, std::forward<F>(swapchainImageContextGetter)) {}

    protected:
        void configureAttachments() override;

        void configurePipelines() override;
    };

    /** Quarter-resolution cloud pass (single fullscreen triangle) into MF_CLOUDS. */
    struct RenderGraphClouds final : vkh::RenderPassGraphGenerator {
        vkh::RenderPassAttachment *colorAttachment = nullptr;
        GPCClouds *clouds = nullptr;

        template<typename F>
            requires std::is_invocable_r_v<vkh::MultiframeImageContext, F>
        explicit RenderGraphClouds(vkh::Engine &engine, vkh::WindowContext &wc, F &&swapchainImageContextGetter) :
            RenderPassGraphGenerator(engine, wc, std::forward<F>(swapchainImageContextGetter)) {}

    protected:
        void configureAttachments() override;

        void configurePipelines() override;
    };

    /** One fullscreen post pass rendering into shared image TARGET (RGBA16F) with pipeline P (bloom levels). */
    template<uint32_t TARGET, typename P>
    struct RenderGraphPost final : vkh::RenderPassGraphGenerator {
        static constexpr uint32_t TARGET_INDEX = TARGET;
        vkh::RenderPassAttachment *colorAttachment = nullptr;
        P *pass = nullptr;

        template<typename F>
            requires std::is_invocable_r_v<vkh::MultiframeImageContext, F>
        explicit RenderGraphPost(vkh::Engine &engine, vkh::WindowContext &wc, F &&swapchainImageContextGetter) :
            RenderPassGraphGenerator(engine, wc, std::forward<F>(swapchainImageContextGetter)) {}

    protected:
        void configureAttachments() override {
            colorAttachment = &appendAttachment(
                    VkAttachmentDescription{.flags = 0,
                                            .format = VK_FORMAT_R16G16B16A16_SFLOAT,
                                            .samples = VK_SAMPLE_COUNT_1_BIT,
                                            .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                            .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
                                            .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                            .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
                                            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                            .finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                    wc.getSharedImageContext().getImageContextMF(TARGET), VkClearValue{.color = {{0, 0, 0, 1}}});
        }

        void configurePipelines() override {
            using enum vkh::RenderPassAttachmentType;
            registerPipeline(&pass, {},
                             vkh::RenderPassAttachmentReferenceDetail{
                                     colorAttachment, {COLOR, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, std::nullopt,
                                     std::nullopt},
                             [] { return vkh::DescIndexPicker{}; });
        }
    };

    /** Swapchain pass: tonemap. Leaves the image in COLOR_ATTACHMENT_OPTIMAL for the ImGui pass that loads it. */
    struct RenderGraphPresent final : vkh::RenderPassGraphGenerator {
        vkh::RenderPassAttachment *swapchainAttachment = nullptr;
        GPCPresent *present = nullptr;

        template<typename F>
            requires std::is_invocable_r_v<vkh::MultiframeImageContext, F>
        explicit RenderGraphPresent(vkh::Engine &engine, vkh::WindowContext &wc, F &&swapchainImageContextGetter) :
            RenderPassGraphGenerator(engine, wc, std::forward<F>(swapchainImageContextGetter)) {}

    protected:
        void configureAttachments() override;

        void configurePipelines() override;
    };
} // namespace merutilm::biome
