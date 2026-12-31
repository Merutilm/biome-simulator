//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-26.
//

#include "RenderGraphs.hpp"

namespace merutilm::biome {

    namespace {
        vkh::DescIndexPicker defaultPicker() { return {}; }
    } // namespace

    void RenderGraphScene::setScene(const ScenePush &push) const {
        for (const GPCSceneBase *pipeline: std::initializer_list<const GPCSceneBase *>{
                     terrainDepth, vegetationDepth, cushionDepth, grassDepth, terrain, vegetation, vegetationOpaque, farTrees, farTerrain, grass, lava, sky,
                     water, fallingWater, wisps, fallingLeaves, animals, mammals, lightning, particles}) {
            pipeline->setScene(push);
        }
    }

    void RenderGraphScene::bindTerrain(const vkh::BufferContext &vertexPool, const vkh::BufferContext &indexPool,
                                       const vkh::BufferContext &chunkTable,
                                       const std::vector<VkAccelerationStructureKHR> &tlas) const {
        terrainDepth->bindBuffers(vertexPool, indexPool, chunkTable, tlas);
        terrain->bindBuffers(vertexPool, indexPool, chunkTable, tlas);
    }

    void RenderGraphScene::bindVegetation(const vkh::BufferContext &vertices, const vkh::BufferContext &indices,
                                          const vkh::BufferContext &instances,
                                          const std::vector<VkAccelerationStructureKHR> &tlas) const {
        vegetationDepth->bindBuffers(vertices, indices, instances, tlas);
        cushionDepth->bindBuffers(vertices, indices, instances, tlas);
        vegetation->bindBuffers(vertices, indices, instances, tlas);
        vegetationOpaque->bindBuffers(vertices, indices, instances, tlas);
    }

    void RenderGraphScene::bindGrass(const vkh::BufferContext &variants, const vkh::BufferContext &tufts,
                                     const vkh::BufferContext &slotChunks, const vkh::BufferContext &visible,
                                     const vkh::BufferContext &commandBuffer,
                                     const std::vector<VkAccelerationStructureKHR> &tlas) const {
        grassDepth->bindBuffers(variants, tufts, slotChunks, visible, commandBuffer, tlas);
        grass->bindBuffers(variants, tufts, slotChunks, visible, commandBuffer, tlas);
    }

    void RenderGraphScene::setTerrainDraws(const vkh::BufferContext &buffer, const VkDeviceSize offset,
                                           const uint32_t count) const {
        terrainDepth->setDraws(buffer, offset, count);
        terrain->setDraws(buffer, offset, count);
    }

    void RenderGraphScene::setVegetationDraws(std::vector<GPCVegetation::Draw> draws,
                                              std::vector<GPCVegetation::Draw> opaqueDraws,
                                              std::vector<GPCVegetation::Draw> cushions) const {
        vegetationDepth->setDraws(draws);
        draws.insert(draws.end(), cushions.begin(), cushions.end());
        cushionDepth->setDraws(std::move(cushions));
        vegetation->setDraws(std::move(draws));
        vegetationOpaque->setDraws(std::move(opaqueDraws));
    }

    void RenderGraphScene::setGrassCommandOffset(const VkDeviceSize offset) const {
        grassDepth->setCommandOffset(offset);
        grass->setCommandOffset(offset);
    }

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
        flowAttachment = &appendAttachment(
                VkAttachmentDescription{.flags = 0,
                                        .format = VK_FORMAT_R16G16_SFLOAT,
                                        .samples = VK_SAMPLE_COUNT_1_BIT,
                                        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
                                        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
                                        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
                                        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                        .finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                shared.getImageContextMF(SharedImageIndices::MF_FLOW), VkClearValue{.color = {{0.0f, 0.0f, 0.0f, 0.0f}}});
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
        registerPipeline(&terrainDepth, {},
                         std::vector<vkh::RenderPassAttachmentReferenceDetail>{
                                 {colorAttachment, {COLOR, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, std::nullopt,
                                  std::nullopt},
                                 {flowAttachment, {COLOR, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, std::nullopt,
                                  std::nullopt},
                                 {depthAttachment, {DEPTH_STENCIL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL},
                                  std::nullopt, std::nullopt}},
                         defaultPicker);
        // same subpass, drawn in registration order: no references of their own, otherwise the subpass would get
        // the attachments twice
        registerPipeline(&vegetationDepth, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&cushionDepth, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&grassDepth, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        // from here on only the nearest opaque surface is shaded
        registerPipeline(&terrain, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&vegetation, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&vegetationOpaque, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&farTrees, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&grass, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&animals, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&mammals, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&farTerrain, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&fallingLeaves, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&lava, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&sky, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&water, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&fallingWater, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&wisps, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
        registerPipeline(&lightning, {}, std::vector<vkh::RenderPassAttachmentReferenceDetail>{}, defaultPicker);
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
