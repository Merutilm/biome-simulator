//
// Created by Claude Opus 5.5 on 2026-12-22.
//

#include "RenderGraphs.hpp"

namespace merutilm::biome {

    namespace {
        vkh::DescIndexPicker defaultPicker() { return {}; }
    } // namespace

    void RenderGraphScene::configureAttachments() {
        auto &shared = wc.getSharedImageContext();
        colorAttachment = &appendAttachment(
                VkAttachmentDescription{.flags = 0,
                                        .format = VK_FORMAT_R16G16B16A16_SFLOAT,
                                        .samples = VK_SAMPLE_COUNT_1_BIT,
                                        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
                                        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
                                        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
                                        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                        .finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                shared.getImageContextMF(SharedImageIndices::MF_SCENE_COLOR),
                VkClearValue{.color = {{0.70f, 0.80f, 0.92f, 1.0f}}});
        depthAttachment = &appendAttachment(
                VkAttachmentDescription{.flags = 0,
                                        .format = VK_FORMAT_D32_SFLOAT,
                                        .samples = VK_SAMPLE_COUNT_1_BIT,
                                        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
                                        .storeOp = VK_ATTACHMENT_STORE_OP_STORE, // light shafts read it
                                        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
                                        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                        .finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                shared.getImageContextMF(SharedImageIndices::MF_SCENE_DEPTH),
                VkClearValue{.depthStencil = {.depth = 1.0f, .stencil = 0}});
    }

    void RenderGraphScene::configurePipelines() {
        using enum vkh::RenderPassAttachmentType;
        registerPipeline(&terrain, {},
                         std::vector<vkh::RenderPassAttachmentReferenceDetail>{
                                 {colorAttachment, {COLOR, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, std::nullopt,
                                  std::nullopt},
                                 {depthAttachment, {DEPTH_STENCIL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL},
                                  std::nullopt, std::nullopt}},
                         defaultPicker);
        // same subpass, drawn in registration order: no references of their own, otherwise the subpass would get
        // the attachments twice
        registerPipeline(&vegetation, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&farTrees, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&grass, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&lava, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&sky, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&water, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&particles, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
    }

    void RenderGraphVolumetric::configureAttachments() {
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
                wc.getSharedImageContext().getImageContextMF(SharedImageIndices::MF_VOLUMETRIC),
                VkClearValue{.color = {{0, 0, 0, 1}}});
    }

    void RenderGraphVolumetric::configurePipelines() {
        using enum vkh::RenderPassAttachmentType;
        registerPipeline(&volumetric, {},
                         vkh::RenderPassAttachmentReferenceDetail{
                                 colorAttachment, {COLOR, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, std::nullopt,
                                 std::nullopt},
                         defaultPicker);
    }

    void RenderGraphClouds::configureAttachments() {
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
                wc.getSharedImageContext().getImageContextMF(SharedImageIndices::MF_CLOUDS),
                VkClearValue{.color = {{0, 0, 0, 1}}});
    }

    void RenderGraphClouds::configurePipelines() {
        using enum vkh::RenderPassAttachmentType;
        registerPipeline(&clouds, {},
                         vkh::RenderPassAttachmentReferenceDetail{
                                 colorAttachment, {COLOR, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, std::nullopt,
                                 std::nullopt},
                         defaultPicker);
    }

    void RenderGraphPresent::configureAttachments() {
        swapchainAttachment = &appendAttachment(
                VkAttachmentDescription{.flags = 0,
                                        .format = engine.getCore().getPhysicalDeviceLoader().getPrimarySurfaceFormat(),
                                        .samples = VK_SAMPLE_COUNT_1_BIT,
                                        .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
                                        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
                                        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                        .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
                swapchainImageContextGetter(), VkClearValue{.color = {{0, 0, 0, 1}}});
    }

    void RenderGraphPresent::configurePipelines() {
        using enum vkh::RenderPassAttachmentType;
        registerPipeline(&present, {},
                         vkh::RenderPassAttachmentReferenceDetail{
                                 swapchainAttachment, {COLOR, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, std::nullopt,
                                 std::nullopt},
                         defaultPicker);
    }
} // namespace merutilm::biome
