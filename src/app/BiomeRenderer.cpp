//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#include "BiomeRenderer.hpp"
#include "../terrain/Rime.hpp"

#include <algorithm>
#include <cmath>
#include <cinttypes>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>

#include <vulkan-helper/engine/executor/RenderPassFullscreenRecorder.hpp>
#include <vulkan-helper/engine/executor/ScopedPipelineBarrierRecorder.hpp>
#include <vulkan-helper/util/RenderContextUtils.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <vulkan-helper/util/Constants.hpp>
#include "../terrain/Wind.hpp"

namespace merutilm::biome {

    namespace {
        // one timestamp after each stage (FrameTimings::NAMES)
        constexpr uint32_t TS_BEGIN = 0;
        constexpr uint32_t TS_PRE = 1;      // TLAS build, grass culling
        constexpr uint32_t TS_GI = 2;
        constexpr uint32_t TS_SCENE = 3;
        constexpr uint32_t TS_VOLUME = 4;   // light shafts + clouds
        constexpr uint32_t TS_TAA = 5;
        constexpr uint32_t TS_BLOOM = 6;    // bloom pyramid + exposure
        constexpr uint32_t TS_PRESENT = 7;
        constexpr uint32_t TS_IMGUI = 8;
        constexpr uint32_t TS_COUNT = 9;

        /** CPU mirror of sunColorAt (scene_common.glsl): sun transmittance (Kasten-Young air mass) x white point. */
        glm::vec3 sunColorCpu(const glm::vec3 sunDir, const float h) {
            const float c = std::clamp(sunDir.y, 0.0f, 1.0f);
            const float zenithDeg = glm::degrees(std::acos(c));
            const float airMass = 1.0f / (c + 0.50572f * std::pow(std::max(96.07995f - zenithDeg, 0.01f), -1.6364f));
            const float a = std::max(h, 0.0f);
            const glm::vec3 column = glm::vec3(5.8e-6f, 13.5e-6f, 33.1e-6f) * 8000.0f * std::exp(-a / 8000.0f) +
                                     glm::vec3(21e-6f * 1.11f * 1200.0f * std::exp(-a / 1200.0f));
            return glm::exp(-column * airMass) * glm::vec3(1.08f, 1.07f, 1.10f);
        }
    } // namespace

    void BiomeRenderer::init() {
        materials = std::make_unique<MaterialTextures>(engine, wc);
        giVolume = std::make_unique<GiVolume>(engine, wc);
        surfaceCache = std::make_unique<SurfaceCache>(engine);
        nearWater = std::make_unique<NearWater>(engine);
        fallingWater = std::make_unique<FallingWater>(engine);
        volcanicSmoke = std::make_unique<VolcanicSmoke>(engine);
        footprints = std::make_unique<Footprints>(engine);
        animalBuffer = std::make_unique<AnimalBuffer>(engine);
        wispBuffer = std::make_unique<WispBuffer>(engine);
        mammalBuffer = std::make_unique<MammalBuffer>(engine, wc);
        waterNet = std::make_unique<DrainageBuffer>(engine, wc, 5);
        farTreeBuffer = std::make_unique<FarTreeBuffer>(engine, wc);
        worldMap = std::make_unique<WorldMap>(engine, wc);
        // RendererImGui's constructor already attached the ImGui render context; these are the scene contexts.
        sceneContext = vkh::RenderContextUtils::attachRenderContext<RenderGraphScene>(
                &sceneGraph, configurators, engine, wc,
                [this] {
                    return wc.getSharedImageContext().getImageContextMF(SharedImageIndices::MF_SCENE_COLOR)[0].extent;
                },
                [this] { return vkh::ImageContext::fromSwapchain(wc.core, wc.getSwapchain()); });
        volumetricContext = vkh::RenderContextUtils::attachRenderContext<RenderGraphVolumetric>(
                &volumetricGraph, configurators, engine, wc,
                [this] {
                    return wc.getSharedImageContext().getImageContextMF(SharedImageIndices::MF_VOLUMETRIC)[0].extent;
                },
                [this] { return vkh::ImageContext::fromSwapchain(wc.core, wc.getSwapchain()); });
        cloudsContext = vkh::RenderContextUtils::attachRenderContext<RenderGraphClouds>(
                &cloudsGraph, configurators, engine, wc,
                [this] { return wc.getSharedImageContext().getImageContextMF(SharedImageIndices::MF_CLOUDS)[0].extent; },
                [this] { return vkh::ImageContext::fromSwapchain(wc.core, wc.getSwapchain()); });
        taaContext = vkh::RenderContextUtils::attachRenderContext<RenderGraphPost<SharedImageIndices::MF_TAA, GPCTaa>>(
                &taaGraph, configurators, engine, wc,
                [this] { return wc.getSharedImageContext().getImageContextMF(SharedImageIndices::MF_TAA)[0].extent; },
                [this] { return vkh::ImageContext::fromSwapchain(wc.core, wc.getSwapchain()); });
        // bloom pyramid: downsample 1..5, then upsample 4..1 (each level a fullscreen pass into its shared image)
        const auto attachPost = [&]<typename G>(G *dummy) {
            G *graph = dummy;
            constexpr uint32_t target = G::TARGET_INDEX;
            bloomContexts.push_back(vkh::RenderContextUtils::attachRenderContext<G>(
                    &graph, configurators, engine, wc,
                    [this] { return wc.getSharedImageContext().getImageContextMF(target)[0].extent; },
                    [this] { return vkh::ImageContext::fromSwapchain(wc.core, wc.getSwapchain()); }));
        };
        using namespace SharedImageIndices;
        constexpr uint32_t D1 = MF_BLOOM_DOWN_1, D2 = D1 + 1, D3 = D1 + 2, D4 = D1 + 3, D5 = D1 + 4;
        constexpr uint32_t U1 = MF_BLOOM_UP_1, U2 = U1 + 1, U3 = U1 + 2, U4 = U1 + 3;
        attachPost(static_cast<RenderGraphPost<D1, GPCBloomDown<MF_TAA, true>> *>(nullptr));
        attachPost(static_cast<RenderGraphPost<D2, GPCBloomDown<D1, false>> *>(nullptr));
        attachPost(static_cast<RenderGraphPost<D3, GPCBloomDown<D2, false>> *>(nullptr));
        attachPost(static_cast<RenderGraphPost<D4, GPCBloomDown<D3, false>> *>(nullptr));
        attachPost(static_cast<RenderGraphPost<D5, GPCBloomDown<D4, false>> *>(nullptr));
        attachPost(static_cast<RenderGraphPost<U4, GPCBloomUp<D5, D4>> *>(nullptr));
        attachPost(static_cast<RenderGraphPost<U3, GPCBloomUp<U4, D3>> *>(nullptr));
        attachPost(static_cast<RenderGraphPost<U2, GPCBloomUp<U3, D2>> *>(nullptr));
        attachPost(static_cast<RenderGraphPost<U1, GPCBloomUp<U2, D1>> *>(nullptr));
        presentContext = vkh::RenderContextUtils::attachRenderContext<RenderGraphPresent>(
                &presentGraph, configurators, engine, wc, [this] { return wc.getSwapchain().getSwapchainExtent(); },
                [this] { return vkh::ImageContext::fromSwapchain(wc.core, wc.getSwapchain()); });
        timestamps = std::make_unique<vkh::TimestampQueryPool>(wc.core, TS_COUNT);
        finishPipelineInitialization();

        exposureBuffer = vkh::BufferContext::createContext(
                wc.core, {.size = 16, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                          .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT});
        vkh::BufferContext::mapMemory(wc.core, exposureBuffer);
        std::memset(exposureBuffer.mappedMemory, 0, 16);
        exposurePass = vkh::ComputePipelineConfigurator::createComputePipeline<CPCExposure>(computeConfigurators, engine, wc);
        exposurePass->bindState(exposureBuffer);
        exposurePass->setGroupCount({1, 1, 1});
        presentGraph->present->bindExposure(exposureBuffer);
        surfaceFill = vkh::ComputePipelineConfigurator::createComputePipeline<CPCSurfaceFill>(computeConfigurators, engine, wc);
        surfaceFill->bindImages(waterNet->getBuffer());
        floodPass = vkh::ComputePipelineConfigurator::createComputePipeline<CPCFlood>(computeConfigurators, engine, wc);
        floodPass->bindImages();
        cloudShadow = vkh::ComputePipelineConfigurator::createComputePipeline<CPCCloudShadow>(computeConfigurators, engine, wc);
        cloudShadow->bindImages();
        nearWaterPass = vkh::ComputePipelineConfigurator::createComputePipeline<CPCNearWater>(computeConfigurators, engine, wc);
        nearWaterPass->bindImages();
        worldMapPass = vkh::ComputePipelineConfigurator::createComputePipeline<CPCWorldMap>(computeConfigurators, engine, wc);
        worldMapPass->bindImage(worldMap->getImage(), worldMap->getWaterNet());
        caveMapPass = vkh::ComputePipelineConfigurator::createComputePipeline<CPCCaveMap>(computeConfigurators, engine, wc);
        caveMapPass->bindImage(worldMap->getImage(), worldMap->getWaterNet());
        mapCloudsPass = vkh::ComputePipelineConfigurator::createComputePipeline<CPCMapClouds>(computeConfigurators, engine, wc);
        mapCloudsPass->bindImage(worldMap->getCloudImage(), worldMap->getWaterNet());
        giPass = vkh::ComputePipelineConfigurator::createComputePipeline<CPCGiUpdate>(computeConfigurators, engine, wc);
        framesBuffer = vkh::BufferContext::createContext(
                wc.core, {.size = FRAME_DATA_STRIDE * vkh::Constants::MAX_FRAMES_IN_FLIGHT,
                          .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                          .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT});
        vkh::BufferContext::mapMemory(wc.core, framesBuffer);
        std::memset(framesBuffer.mappedMemory, 0, FRAME_DATA_STRIDE * vkh::Constants::MAX_FRAMES_IN_FLIGHT);
        cloudsGraph->clouds->bindFrames(framesBuffer);
        sceneGraph->lightning->bindFrames(framesBuffer);
        taaGraph->pass->bindFrames(framesBuffer);
        presentGraph->present->bindFrames(framesBuffer);
    }

    void BiomeRenderer::cleanup() {
        wc.core.getLogicalDevice().waitDeviceIdle();
        timestamps.reset();
        computeConfigurators.clear();
        vkh::BufferContext::destroyContext(wc.core, exposureBuffer);
        vkh::BufferContext::destroyContext(wc.core, framesBuffer);
        worldMap.reset();
        waterNet.reset();
        surfaceCache.reset();
        nearWater.reset();
        giVolume.reset();
        materials.reset();
    }

    void BiomeRenderer::cmdDlss(const VkCommandBuffer cbh, const uint32_t frameIndex, const VkExtent2D internal,
                                const glm::vec2 jitterNdc, const PostSettings &post) {
        auto &shared = wc.getSharedImageContext();
        const vkh::ImageContext &color = shared.getImageContextMF(SharedImageIndices::MF_DLSS_COLOR)[frameIndex];
        const vkh::ImageContext &motion = shared.getImageContextMF(SharedImageIndices::MF_DLSS_MOTION)[frameIndex];
        const vkh::ImageContext &depth = shared.getImageContextMF(SharedImageIndices::MF_SCENE_DEPTH)[frameIndex];
        const vkh::ImageContext &output = shared.getImageContextMF(SharedImageIndices::MF_TAA)[frameIndex];
        const auto barrier = [cbh](const VkImage image, const VkImageLayout from, const VkImageLayout to,
                                   const VkAccessFlags srcAccess, const VkAccessFlags dstAccess,
                                   const VkPipelineStageFlags srcStage, const VkPipelineStageFlags dstStage) {
            const VkImageMemoryBarrier b = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                                            .srcAccessMask = srcAccess,
                                            .dstAccessMask = dstAccess,
                                            .oldLayout = from,
                                            .newLayout = to,
                                            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                            .image = image,
                                            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
            vkCmdPipelineBarrier(cbh, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &b);
        };
        // inputs: written by dlss_prep.comp (previous contents are not needed)
        for (const VkImage image: {color.image, motion.image}) {
            barrier(image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0, VK_ACCESS_SHADER_WRITE_BIT,
                    VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        }
        dlssPrep->setSlot(frameIndex);
        dlssPrep->setGroupCount({(internal.width + 7) / 8, (internal.height + 7) / 8, 1});
        dlssPrep->cmdRender(cbh, frameIndex, {});
        for (const VkImage image: {color.image, motion.image}) {
            barrier(image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_SHADER_WRITE_BIT,
                    VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        }
        // output: this frame's TAA image (sampled by the bloom / present passes afterwards)
        barrier(output.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0,
                VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        const auto img = [](const vkh::ImageContext &c) {
            return DlssUpscaler::Image{.image = c.image, .view = c.imageView, .format = c.imageFormat, .extent = c.extent};
        };
        bool evaluated = dlss->prepare(cbh, internal, output.extent, post.dlssQuality);
        if (evaluated) {
            // jitter of the projection in input pixels (fd.jitter is jitterNdc / 2 in UV)
            evaluated = dlss->evaluate(cbh, {.color = img(color),
                                             .depth = img(depth),
                                             .motion = img(motion),
                                             .output = img(output),
                                             .jitterPixelsX = jitterNdc.x * 0.5f * static_cast<float>(internal.width),
                                             .jitterPixelsY = jitterNdc.y * 0.5f * static_cast<float>(internal.height),
                                             .reset = dlssReset});
        }
        if (!evaluated) { // keep the frame valid: black output instead of garbage (status shows the reason)
            barrier(output.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT);
            constexpr VkClearColorValue black = {{0.0f, 0.0f, 0.0f, 1.0f}};
            const VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdClearColorImage(cbh, output.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
            barrier(output.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        } else {
            barrier(output.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        }
        dlssReset = false;
    }

    void BiomeRenderer::attachDlss(DlssUpscaler &upscaler) {
        if (!upscaler.available() || dlssPrep != nullptr) return;
        dlss = &upscaler;
        dlssPrep = vkh::ComputePipelineConfigurator::createComputePipeline<CPCDlssPrep>(computeConfigurators, engine, wc);
        dlssPrep->bindFrames(framesBuffer);
    }

    void BiomeRenderer::bindStreamer(ChunkStreamer &chunkStreamer) {
        streamer = &chunkStreamer;
        sceneGraph->bindTerrain(streamer->getVertexBuffer(), streamer->getIndexBuffer(), streamer->getTableBuffer(),
                                streamer->getAccel().tlasHandles());
        volumetricGraph->volumetric->bindTlas(streamer->getAccel().tlasHandles());
        sceneGraph->particles->bindTlas(streamer->getAccel().tlasHandles());
        sceneGraph->animals->bindTlas(streamer->getAccel().tlasHandles());
        sceneGraph->mammals->bindTlas(streamer->getAccel().tlasHandles());
        sceneGraph->fallingWater->bindTlas(streamer->getAccel().tlasHandles());
        sceneGraph->wisps->bindTlas(streamer->getAccel().tlasHandles());
        sceneGraph->fallingLeaves->bindTlas(streamer->getAccel().tlasHandles());
        sceneGraph->farTerrain->bindSurface();
        sceneGraph->farTrees->bindBuffers(farTreeBuffer->getBuffer(), streamer->getAccel().tlasHandles());
        sceneGraph->water->bindBuffers(streamer->getVertexBuffer(), streamer->getIndexBuffer(), streamer->getTableBuffer(),
                                       streamer->getAccel().tlasHandles());
        giPass->bindBuffers(streamer->getVertexBuffer(), streamer->getIndexBuffer(), streamer->getTableBuffer(),
                            streamer->getAccel().tlasHandles());
    }

    void BiomeRenderer::setRings(const Wildlife &wildlife, const glm::dvec3 &camera) {
        const std::vector<Herds::Drinker> &drinkers = wildlife.getHerds().getDrinkers();
        rings.clear();
        for (const Herds::Drinker &drinker: drinkers) {
            rings.push_back({.lip = {drinker.at.x - camera.x, drinker.level, drinker.at.y - camera.z, drinker.strength},
                             .direction = {drinker.since + drinker.over, drinker.over, drinker.dice, 0.0f}});
        }
        std::ranges::sort(rings, {}, [](const FallingWater::Place &ring) { return glm::length(glm::vec2(ring.lip.x, ring.lip.z)); });
        if (rings.size() > FallingWater::MAX_RINGS) rings.resize(FallingWater::MAX_RINGS);
    }

    void BiomeRenderer::setWisps(const Wildlife &wildlife, const glm::dvec3 &camera, const float temperature, const float humidity, const glm::vec3 sun,
                                 const float storm) const {
        // spiders sleep where it freezes
        const std::vector<Web> webs = vegetation != nullptr && temperature > 0.0f ? vegetation->websNear(camera) : std::vector<Web>();
        const float dew = webs.empty() ? 0.0f : calc::rime_at(temperature, humidity, calc::rime_fall(sun), calc::rime_clouds(storm)).x;
        wispBuffer->write(wildlife.getHerds().getPuffs(), webs, camera, dew, storm);
    }

    void BiomeRenderer::bindVegetation(VegetationLibrary &library) {
        vegetation = &library;
        sceneGraph->bindVegetation(library.getVertexBuffer(), library.getIndexBuffer(), library.getInstanceBuffer(),
                                   streamer->getAccel().tlasHandles());
    }

    void BiomeRenderer::bindGrass(GrassSystem &system) {
        grass = &system;
        sceneGraph->bindGrass(system.getVariantBuffer(), system.getTuftBuffer(), system.getSlotChunkBuffer(),
                              system.getVisibleBuffer(), system.getCommandBuffer(), streamer->getAccel().tlasHandles());
    }

    void BiomeRenderer::setSwampVisible(const bool visible) { sceneGraph->water->setSwampVisible(visible); }

    void BiomeRenderer::cmdRenderOffscreen() {
        const VkCommandBuffer cbh = wc.getCommandBufferGroup().getCommandBuffer(frameIndex).getCommandBufferHandle();

        if (loading) return;
        if (mapOpen) {
            worldMap->cmdUpdate(cbh, frameIndex, worldMap->showsPassages() ? *caveMapPass : *worldMapPass);
            worldMap->cmdUpdateClouds(cbh, frameIndex, *mapCloudsPass);
            return;
        }

        // this frame's fence was waited in Renderer::render, so its previous queries are complete
        if (const auto ms = timestamps->fetchMilliseconds(frameIndex)) {
            FrameTimings t;
            for (uint32_t i = 0; i < FrameTimings::STAGES; ++i) t.stageMs[i] = (*ms)[i + 1] - (*ms)[i];
            t.sceneMs = t.stageMs[2];
            t.presentMs = (*ms)[TS_PRESENT] - (*ms)[TS_SCENE];
            t.imguiMs = t.stageMs[7];
            t.totalMs = (*ms)[TS_IMGUI] - (*ms)[TS_BEGIN];
            lastTimings = t;
        }
        timestamps->cmdReset(cbh, frameIndex);
        timestamps->cmdWrite(cbh, frameIndex, TS_BEGIN, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT);

        // TAA images start undefined: the first frame samples the other frame's image as history, so both are cleared
        // and moved to SHADER_READ_ONLY before any use (the history is ignored while invalid, the layout is not)
        if (taaImagesUndefined) {
            for (const vkh::ImageContext &image: wc.getSharedImageContext().getImageContextMF(SharedImageIndices::MF_TAA)) {
                const VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                VkImageMemoryBarrier toTransfer = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                                                   .pNext = nullptr,
                                                   .srcAccessMask = 0,
                                                   .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                                                   .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                                   .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                                   .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                                   .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                                   .image = image.image,
                                                   .subresourceRange = range};
                vkCmdPipelineBarrier(cbh, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr,
                                     0, nullptr, 1, &toTransfer);
                constexpr VkClearColorValue black = {{0.0f, 0.0f, 0.0f, 1.0f}};
                vkCmdClearColorImage(cbh, image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
                VkImageMemoryBarrier toRead = toTransfer;
                toRead.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                toRead.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
                toRead.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                toRead.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                vkCmdPipelineBarrier(cbh, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0,
                                     nullptr, 0, nullptr, 1, &toRead);
            }

            // the clouds pass reads the clouds and the depth of the other frame: ignored at first, but the layout must fit
            const auto toRead = [cbh](const vkh::ImageContext &image, const VkImageAspectFlags aspect) {
                const VkImageMemoryBarrier barrier = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                                                      .pNext = nullptr,
                                                      .srcAccessMask = 0,
                                                      .dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
                                                      .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                                      .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                                      .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                                      .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                                      .image = image.image,
                                                      .subresourceRange = {aspect, 0, 1, 0, 1}};
                vkCmdPipelineBarrier(cbh, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0,
                                     nullptr, 0, nullptr, 1, &barrier);
            };
            auto &shared = wc.getSharedImageContext();
            for (const vkh::ImageContext &image: shared.getImageContextMF(SharedImageIndices::MF_CLOUDS)) toRead(image, VK_IMAGE_ASPECT_COLOR_BIT);
            for (const vkh::ImageContext &image: shared.getImageContextMF(SharedImageIndices::MF_SCENE_DEPTH)) toRead(image, VK_IMAGE_ASPECT_DEPTH_BIT);
            taaImagesUndefined = false;
        }
        {
            // the frame before may still read the clouds and the depth that this frame overwrites
            vkh::ScopedPipelineBarrierRecorder barrier(cbh);
            barrier.cmdMemoryBarrier(VK_ACCESS_SHADER_READ_BIT,
                                     VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                                     VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                     VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                             VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT);
        }

        // realism flags (graphics options) into the scene flag word
        {
            uint32_t flags = static_cast<uint32_t>(scene.params.z);
            if (!post.clouds) flags |= RENDER_NO_CLOUDS;
            if (!post.gi) flags |= RENDER_NO_GI;
            if (!post.ao) flags |= RENDER_NO_AO;
            if (post.debugGi) flags |= RENDER_DEBUG_GI;
            scene.params.z = static_cast<float>(flags);
        }
        // TAA: sub-pixel Halton (2, 3) jitter of the scene projection (16-sample cycle)
        const glm::mat4 unjittered = scene.viewProj;
        const VkExtent2D internal = wc.getSharedImageContext().getImageContextMF(SharedImageIndices::MF_SCENE_COLOR)[0].extent;
        glm::vec2 jitter(0.0f);
        if (post.taa) {
            const auto halton = [](uint32_t i, const uint32_t base) {
                float f = 1.0f, r = 0.0f;
                for (++i; i > 0; i /= base) {
                    f /= static_cast<float>(base);
                    r += f * static_cast<float>(i % base);
                }
                return r;
            };
            const uint32_t k = static_cast<uint32_t>(temporalFrame % 16);
            jitter = glm::vec2((halton(k, 2) - 0.5f) * 2.0f / static_cast<float>(internal.width),
                               (halton(k, 3) - 0.5f) * 2.0f / static_cast<float>(internal.height));
            scene.viewProj = glm::translate(glm::mat4(1.0f), glm::vec3(jitter, 0.0f)) * unjittered;
        }
        {
            const glm::dvec3 delta = cameraPosition - prevCameraPosition;
            const bool valid = !historyReset && temporalFrame > 0 && glm::length(delta) < 200.0;
            FrameData fd{};
            fd.invViewProj = glm::inverse(scene.viewProj);
            fd.prevViewProj = prevViewProj;
            fd.cameraDelta = glm::vec4(glm::vec3(delta), valid ? 1.0f : 0.0f);
            fd.jitter = glm::vec4(jitter * 0.5f, scene.cameraFrac.w - prevSceneTime, static_cast<float>(temporalFrame % 64));
            prevSceneTime = scene.cameraFrac.w;
            fd.camera = glm::vec4(0.0f, post.dof, post.motionBlur, post.dt);
            fd.look = glm::vec4(post.vignette, post.grain, post.grading, scene.cameraFrac.w);
            fd.dream = glm::vec4(post.dream, 0.0f, 0.0f, 0.0f);
            fd.panelShade = glm::vec4(post.panel.shade, post.panel.opacity);
            fd.panelShape = glm::vec4(post.panel.width, post.panel.fade, 0.0f, 0.0f);
            fd.lightning = lightning;
            fd.lightningForm = lightningForm;
            const glm::vec2 flash = {lightning.w, std::max(glm::length(glm::vec3(scene.sunDir)) - 1.0005f, 0.0f)};
            fd.lightningRise = glm::vec4(flash - lightningBefore, 0.0f, 0.0f);
            lightningBefore = flash;
            std::memcpy(framesBuffer.mappedMemory + FRAME_DATA_STRIDE * frameIndex, &fd, sizeof(fd));
            if (std::getenv("BIOME_SIM_DEBUG_TAA")) {
                std::printf("[taa] frame %" PRIu64 " delta %.4f m valid %d jitter %.6f %.6f\n",
                            static_cast<uint64_t>(temporalFrame), glm::length(delta), valid ? 1 : 0, jitter.x, jitter.y);
                std::fflush(stdout);
            }
            prevViewProj = unjittered;
            prevCameraPosition = cameraPosition;
            historyReset = false;
            ++temporalFrame;
        }
        volcanicSmoke->update(seedOf(scene), {cameraPosition.x, cameraPosition.z});
        surfaceCache->cmdUpdate(cbh, frameIndex, scene, flood, *surfaceFill, *floodPass, *cloudShadow);
        if (streamer != nullptr) {
            // this frame's fence was waited: its slice of the draw buffer is free to overwrite
            const uint32_t drawCount = streamer->writeDraws(frameIndex, scene.viewProj, cameraPosition);
            sceneGraph->setTerrainDraws(streamer->getDrawBuffer(), ChunkStreamer::drawOffset(frameIndex), drawCount);
            // shadow rays: TLAS over every resident chunk, camera-chunk relative like the raster pass
            uint32_t instanceCount = streamer->writeInstances(frameIndex, glm::ivec3(scene.cameraChunk));
            if (vegetation != nullptr) {
                vegetation->setAnimals(mammalBuffer->getBalls(), glm::normalize(glm::vec3(scene.sunDir)));
                instanceCount += vegetation->writeFrame(
                        frameIndex, cameraPosition, glm::ivec3(scene.cameraChunk), scene.viewProj, scene.cameraFrac.w,
                        calc::gale_share(stormOf(scene)),
                        streamer->getAccel().instances(frameIndex) + instanceCount,
                        std::min(Constants::MAX_TLAS_INSTANCES - instanceCount, Constants::MAX_VEGETATION_INSTANCES));
                std::vector<GPCVegetation::Draw> draws, opaqueDraws, cushions;
                for (const auto &d: vegetation->getFrameDraws()) {
                    (d.opaque ? opaqueDraws : d.cushion ? cushions : draws).push_back({d.indexCount, d.firstIndex, d.vertexOffset, d.instanceCount, d.firstInstance});
                }
                sceneGraph->setVegetationDraws(std::move(draws), std::move(opaqueDraws), std::move(cushions));
            }
            streamer->getAccel().cmdBuildTlas(cbh, frameIndex, instanceCount);
            if (grass != nullptr) {
                mammalBuffer->setLight(glm::normalize(glm::vec3(scene.sunDir)), static_cast<float>(static_cast<uint32_t>(scene.params.z) >> MOON_AGE_SHIFT & 4095u) / 4096.0f);
                grass->cmdFrame(cbh, frameIndex, streamer->getSeed(), glm::ivec3(scene.cameraChunk),
                                glm::vec3(scene.cameraFrac), scene.viewProj,
                                {.time = scene.cameraFrac.w, .storm = stormOf(scene), .trodden = flood.dry() ? 0.0f : 2.0f, .rime = calc::rime_fall(glm::normalize(glm::vec3(scene.sunDir)))});
                sceneGraph->setGrassCommandOffset(static_cast<VkDeviceSize>(frameIndex) * GrassSystem::COMMAND_STRIDE);
            }
        }
        std::vector<FallingWater::Place> snow;
        if (vegetation != nullptr) {
            snowFalls.update(post.dt, scene.cameraFrac.w, calc::gale_share(stormOf(scene)), seedOf(scene), cameraPosition, vegetation->getSnowHosts());
            vegetation->setBareBoughs(snowFalls.getBareBoughs());
            for (const SnowFalls::Fall &fall: snowFalls.getFalls()) {
                snow.push_back({.lip = glm::vec4(glm::vec3(fall.from - cameraPosition), fall.size),
                                .direction = {fall.drift, fall.ground - static_cast<float>(fall.from.y), 2.0f + fall.age}});
            }
        }
        fallingWater->update(seedOf(scene), {cameraPosition.x, cameraPosition.z}, sea, breakers.getClock(), snow, rings);
        nearWater->cmdUpdate(cbh, frameIndex, scene, sea, breakers, flood, *nearWaterPass);
        timestamps->cmdWrite(cbh, frameIndex, TS_PRE, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
        if (streamer != nullptr && giPass->isBound() && (static_cast<uint32_t>(scene.params.z) & RENDER_NO_GI) == 0) {
            const uint32_t probes = giVolume->cmdBeginFrame(cbh, glm::ivec3(scene.cameraChunk), glm::vec3(scene.cameraFrac),
                                                             glm::vec3(scene.sunDir));

            // the averages of the probes would keep a flash of lightning for seconds
            ScenePush steady = scene;
            steady.sunDir = glm::vec4(glm::normalize(glm::vec3(scene.sunDir)), scene.sunDir.w);
            giPass->setScene(steady);
            giPass->setGroupCount({(probes + 63) / 64, 1, 1});
            giPass->cmdRender(cbh, frameIndex, {});
            vkh::ScopedPipelineBarrierRecorder barrier(cbh);
            barrier.cmdMemoryBarrier(VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                                     VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        }
        timestamps->cmdWrite(cbh, frameIndex, TS_GI, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
        sceneGraph->setScene(scene);
        sceneGraph->farTrees->setEnabled(post.farTrees && vegetation != nullptr);
        sceneGraph->farTerrain->setEnabled(post.farTerrain);
        sceneGraph->particles->enabled = post.particles;
        sceneGraph->lightning->visible = lightning.w > 0.0f && lightningForm.y > 0.5f;
        sceneGraph->fallingLeaves->enabled = post.particles;
        volumetricGraph->volumetric->setScene(scene);
        vkh::RenderPassFullscreenRecorder::cmdFullscreenInternalRenderPass(wc, *sceneContext, frameIndex);
        timestamps->cmdWrite(cbh, frameIndex, TS_SCENE, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);

        {
            // the render pass' implicit external dependency does not cover a later sampled read (color, depth)
            vkh::ScopedPipelineBarrierRecorder barrier(cbh);
            barrier.cmdMemoryBarrier(VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                                     VK_ACCESS_SHADER_READ_BIT,
                                     VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                             VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                                     VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT); // + DLSS inputs
        }
        vkh::RenderPassFullscreenRecorder::cmdFullscreenInternalRenderPass(wc, *volumetricContext, frameIndex);
        cloudsGraph->clouds->setScene(scene);
        vkh::RenderPassFullscreenRecorder::cmdFullscreenInternalRenderPass(wc, *cloudsContext, frameIndex);
        timestamps->cmdWrite(cbh, frameIndex, TS_VOLUME, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
        {
            vkh::ScopedPipelineBarrierRecorder barrier(cbh);
            barrier.cmdMemoryBarrier(VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                                     VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                     VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT); // + DLSS inputs
        }
        if (dlss != nullptr && post.dlss && post.taa) {
            cmdDlss(cbh, frameIndex, internal, jitter, post);
        } else {
            // composite + TAAU (reads the other frame's TAA image as history)
            static const uint32_t debugMode = std::getenv("BIOME_SIM_DEBUG_NAN") ? std::atoi(std::getenv("BIOME_SIM_DEBUG_NAN")) : 0;
            taaGraph->pass->setPush(glm::uvec4(frameIndex, post.taa ? 1u : 0u, debugMode, 0u));
            vkh::RenderPassFullscreenRecorder::cmdFullscreenInternalRenderPass(wc, *taaContext, frameIndex);
            dlssReset = true; // the DLSS history is stale after TAAU frames
        }
        timestamps->cmdWrite(cbh, frameIndex, TS_TAA, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
        {
            vkh::ScopedPipelineBarrierRecorder barrier(cbh);
            barrier.cmdMemoryBarrier(VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                                     VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                     VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        }

        // bloom pyramid
        for (vkh::RenderContext *context: bloomContexts) {
            vkh::RenderPassFullscreenRecorder::cmdFullscreenInternalRenderPass(wc, *context, frameIndex);
            vkh::ScopedPipelineBarrierRecorder barrier(cbh);
            barrier.cmdMemoryBarrier(VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                                     VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                     VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        }
        // eye adaptation (reads the 1/32 level)
        {
            const VkExtent2D extent = wc.getSharedImageContext().getImageContextMF(SharedImageIndices::MF_BLOOM_DOWN_1)[0].extent;
            if (extent.width != lastBloomExtent.width || extent.height != lastBloomExtent.height) {
                lastBloomExtent = extent;
                exposurePass->writeAll(); // recreated shared images
            }
            exposurePass->setParams({post.dt, post.autoExposure ? 1.0f : 0.0f, post.compensation, post.resetExposure ? 1.0f : 0.0f,
                                     post.exposureFloor});
            exposurePass->cmdRender(cbh, frameIndex, {});
            vkh::ScopedPipelineBarrierRecorder barrier(cbh);
            barrier.cmdMemoryBarrier(VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_HOST_READ_BIT,
                                     VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                     VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_HOST_BIT);
        }
        timestamps->cmdWrite(cbh, frameIndex, TS_BLOOM, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
        {
            const glm::vec3 sunDir = glm::normalize(glm::vec3(scene.sunDir));
            const glm::vec3 sunColor = sunColorCpu(sunDir, static_cast<float>(cameraPosition.y)) * scene.sunDir.w;
            presentGraph->present->setPush({unjittered, scene.sunDir, glm::vec4(sunColor, post.lensFlare),
                                            glm::vec4(post.bloom, post.glare, post.scotopic ? 1.0f : 0.0f,
                                                      scene.cameraFrac.w),
                                            glm::uvec4(frameIndex, 0u, 0u, 0u)});
        }
    }

    void BiomeRenderer::cmdRender(const uint32_t swapchainImageIndex) {
        const VkCommandBuffer cbh = wc.getCommandBufferGroup().getCommandBuffer(frameIndex).getCommandBufferHandle();

        if (loading || mapOpen) {
            {
                // the ImGui pass expects the layout that the present pass leaves
                vkh::ScopedPipelineBarrierRecorder barrier(cbh);
                barrier.cmdImageMemoryBarrier(wc.getSwapchain().getSwapchainImages()[swapchainImageIndex], 0,
                                              VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                              VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                              VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                              VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
            }
            RendererImGui::cmdRender(swapchainImageIndex);
            return;
        }
        vkh::RenderPassFullscreenRecorder::cmdFullscreenForSwapchainRenderPass(wc, *presentContext, frameIndex,
                                                                               swapchainImageIndex);
        timestamps->cmdWrite(cbh, frameIndex, TS_PRESENT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);

        RendererImGui::cmdRender(swapchainImageIndex);
        timestamps->cmdWrite(cbh, frameIndex, TS_IMGUI, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    }
} // namespace merutilm::biome
