//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#include "ScenePipelines.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include "PostComputePipelines.hpp"
#include <vulkan-helper/engine/repo/GlobalSamplerRepo.hpp>
#include <vulkan-helper/engine/img/StorageImage.hpp>
#include "render/AnimalBuffer.hpp"
#include "render/WispBuffer.hpp"
#include "render/FallingWater.hpp"
#include "render/Footprints.hpp"
#include "render/MammalBuffer.hpp"
#include "render/NearWater.hpp"
#include "render/VolcanicSmoke.hpp"
#include "render/GiVolume.hpp"
#include "render/MaterialTextures.hpp"
#include "render/SurfaceCache.hpp"
#include "terrain/TerrainLayout.hpp"

namespace merutilm::biome {

    namespace {
        VkSamplerCreateInfo samplerInfo(const VkFilter filter) {
            return {.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                    .pNext = nullptr,
                    .flags = 0,
                    .magFilter = filter,
                    .minFilter = filter,
                    .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
                    .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                    .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                    .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                    .mipLodBias = 0,
                    .anisotropyEnable = VK_FALSE,
                    .maxAnisotropy = 1,
                    .compareEnable = VK_FALSE,
                    .compareOp = VK_COMPARE_OP_ALWAYS,
                    .minLod = 0,
                    .maxLod = 0,
                    .borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK,
                    .unnormalizedCoordinates = VK_FALSE};
        }

        VkSamplerCreateInfo repeatSamplerInfo() {
            VkSamplerCreateInfo info = samplerInfo(VK_FILTER_LINEAR);
            info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
            info.addressModeU = info.addressModeV = info.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
            info.maxLod = VK_LOD_CLAMP_NONE;

            // ground seen at a flat angle stays sharp
            info.anisotropyEnable = VK_TRUE;
            info.maxAnisotropy = 8;
            return info;
        }
    } // namespace

    void GPCSceneBase::appendSurfaceInputs(vkh::DescriptorManager &manager, const uint32_t base) {
        vkh::Sampler &repeat = pickFromGlobalRepository<vkh::GlobalSamplerRepo, vkh::Sampler &>(repeatSamplerInfo());
        const MaterialTextures &materials = MaterialTextures::get();
        auto albedo = std::make_unique<vkh::CombinedImageSampler>(wc.core, repeat, false);
        albedo->setImageContext(materials.getAlbedo());
        auto surface = std::make_unique<vkh::CombinedImageSampler>(wc.core, repeat, false);
        surface->setImageContext(materials.getSurface());
        manager.appendCombinedImgSampler(base, VK_SHADER_STAGE_FRAGMENT_BIT, std::move(albedo));
        manager.appendCombinedImgSampler(base + 1, VK_SHADER_STAGE_FRAGMENT_BIT, std::move(surface));
        manager.appendExternSSBO(base + 2, VK_SHADER_STAGE_FRAGMENT_BIT,
                                 std::make_unique<vkh::ExternShaderStorage>(GiVolume::get().getBuffer()));
    }

    void GPCSceneBase::configurePushConstant(vkh::PipelineLayoutManager &pipelineLayoutManager) {
        vkh::HostDataObjectManager manager;
        manager.reserve<ScenePush>(PUSH_SCENE);
        scenePush = std::make_unique<vkh::PushConstant>(VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                                        std::move(manager));
        pipelineLayoutManager.appendPushConstantManager(scenePush.get());
    }

    std::vector<VkGraphicsPipelineCreateInfo>
    GPCSceneBase::generatePipelineInfo(const vkh::PipelineManager &pipelineManager, vkh::RenderPass *rp,
                                       const uint32_t subpass,
                                       vkh::GraphicsPipelineConfiguration &pipelineConfiguration) {
        auto infos = BufferlessGraphicsPipelineConfigurator::generatePipelineInfo(pipelineManager, rp, subpass, pipelineConfiguration);
        if (getFlowTarget() != FlowTarget::NONE) {
            // the create infos point to these states
            auto &states = pipelineConfiguration.colorBlendAttachmentStates;
            VkPipelineColorBlendAttachmentState flow = {};
            if (getFlowTarget() == FlowTarget::WRITES) flow.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT;
            states.push_back(flow);
            pipelineConfiguration.colorBlendStateCreateInfo.attachmentCount = static_cast<uint32_t>(states.size());
            pipelineConfiguration.colorBlendStateCreateInfo.pAttachments = states.data();
        }
        return infos;
    }

    // ---------------- depth prepass ----------------

    vkh::GraphicsPipelineConfigurator::RasterOptions GPCPrepassed::getRasterOptions() const {
        const bool shading = pass == ScenePass::SHADING;
        RasterOptions options;
        options.depthWrite = !shading;
        options.depthCompareOp = shading ? VK_COMPARE_OP_EQUAL : VK_COMPARE_OP_LESS;
        return options;
    }

    std::vector<VkGraphicsPipelineCreateInfo>
    GPCPrepassed::generatePipelineInfo(const vkh::PipelineManager &pipelineManager, vkh::RenderPass *rp,
                                       const uint32_t subpass,
                                       vkh::GraphicsPipelineConfiguration &pipelineConfiguration) {
        auto infos = GPCSceneBase::generatePipelineInfo(pipelineManager, rp, subpass, pipelineConfiguration);
        if (pass == ScenePass::DEPTH) {
            // the create infos point to these states
            for (auto &state: pipelineConfiguration.colorBlendAttachmentStates) state.colorWriteMask = 0;
        }
        return infos;
    }

    // ---------------- terrain ----------------

    void GPCTerrain::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::DescriptorManager manager;
        manager.appendExternSSBO(0, VK_SHADER_STAGE_VERTEX_BIT,
                                 std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        manager.appendExternSSBO(1, VK_SHADER_STAGE_VERTEX_BIT,
                                 std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        // written by bindBuffers once the TLAS exist (no null acceleration structure descriptors)
        manager.appendAccelerationStructure(2, VK_SHADER_STAGE_FRAGMENT_BIT,
                                            std::make_unique<vkh::ExternAccelerationStructure>());
        appendSurfaceInputs(manager, 3);
        SurfaceCache::get().appendInputs(manager, 6, VK_SHADER_STAGE_FRAGMENT_BIT);
        manager.appendExternSSBO(9, VK_SHADER_STAGE_FRAGMENT_BIT, std::make_unique<vkh::ExternShaderStorage>(Footprints::get().getBuffer()));
        manager.appendExternSSBO(10, VK_SHADER_STAGE_FRAGMENT_BIT, std::make_unique<vkh::ExternShaderStorage>(MammalBuffer::get().getShades()));
        NearWater::get().appendInput(manager, 11);
        appendUniqueDescriptor(SET_TERRAIN, descriptors, std::move(manager));
    }

    void GPCTerrain::bindBuffers(const vkh::BufferContext &vertexPool, const vkh::BufferContext &indexPool,
                                 const vkh::BufferContext &chunkTable,
                                 const std::vector<VkAccelerationStructureKHR> &tlas) {
        indexBuffer = &indexPool;
        vkh::Descriptor &descriptor = getDescriptor(SET_TERRAIN);
        descriptor.get<vkh::ExternAccelerationStructure>(0, 2).handles = tlas;
        descriptor.get<vkh::ExternShaderStorage>(0, 0).context = vertexPool;
        descriptor.get<vkh::ExternShaderStorage>(0, 1).context = chunkTable;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void GPCTerrain::cmdRender(const VkCommandBuffer cbh, const uint32_t frameIndex,
                               vkh::DescIndexPicker &&descIndices) {
        if (drawBuffer == nullptr || indexBuffer == nullptr || drawCount == 0) {
            return;
        }
        pipeline->cmdBindAll(cbh, specializationIndex, frameIndex, std::move(descIndices));
        cmdPushAll(cbh);
        cmdBindIndexBuffer(cbh, *indexBuffer, 0, VK_INDEX_TYPE_UINT16);
        cmdDrawIndexedIndirect(cbh, *drawBuffer, drawOffset, drawCount); // multiDrawIndirect when drawCount > 1
    }

    // ---------------- water ----------------

    void GPCWater::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::DescriptorManager manager;
        for (uint32_t binding = 0; binding < 3; ++binding) { // vertex pool, index pool, chunk table
            manager.appendExternSSBO(binding, VK_SHADER_STAGE_FRAGMENT_BIT,
                                     std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        }
        manager.appendAccelerationStructure(3, VK_SHADER_STAGE_FRAGMENT_BIT,
                                            std::make_unique<vkh::ExternAccelerationStructure>());
        appendSurfaceInputs(manager, 4);
        SurfaceCache::get().appendInputs(manager, 7, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT);
        manager.appendExternSSBO(10, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                 std::make_unique<vkh::ExternShaderStorage>(FallingWater::get().getBuffer()));
        NearWater::get().appendInput(manager, 11, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT);
        appendUniqueDescriptor(SET_WATER, descriptors, std::move(manager));
    }

    void GPCWater::bindBuffers(const vkh::BufferContext &vertexPool, const vkh::BufferContext &indexPool,
                               const vkh::BufferContext &chunkTable, const std::vector<VkAccelerationStructureKHR> &tlas) {
        vkh::Descriptor &descriptor = getDescriptor(SET_WATER);
        descriptor.get<vkh::ExternShaderStorage>(0, 0).context = vertexPool;
        descriptor.get<vkh::ExternShaderStorage>(0, 1).context = indexPool;
        descriptor.get<vkh::ExternShaderStorage>(0, 2).context = chunkTable;
        descriptor.get<vkh::ExternAccelerationStructure>(0, 3).handles = tlas;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void GPCWater::cmdRender(const VkCommandBuffer cbh, const uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) {
        pipeline->cmdBindAll(cbh, specializationIndex, frameIndex, std::move(descIndices));
        cmdPushAll(cbh);

        // even instance: sea; odd: inland water (only when some is near the camera); half of it: the list of FallingWater
        const uint32_t instance = 2 * FallingWater::get().getList();
        vkCmdDraw(cbh, SEA_QUADS * 6, 1, 0, instance);
        if (swampVisible) vkCmdDraw(cbh, GRID_QUADS * GRID_QUADS * 6, 1, 0, instance + 1);
    }

    // ---------------- far tree impostors ----------------

    void GPCFarTrees::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::DescriptorManager manager;
        manager.appendAccelerationStructure(0, VK_SHADER_STAGE_FRAGMENT_BIT,
                                            std::make_unique<vkh::ExternAccelerationStructure>());
        SurfaceCache::get().appendInputs(manager, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT);
        manager.appendExternSSBO(4, VK_SHADER_STAGE_VERTEX_BIT,
                                 std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        appendUniqueDescriptor(SET_INPUTS, descriptors, std::move(manager));
    }

    void GPCFarTrees::bindBuffers(const vkh::BufferContext &farTrees, const std::vector<VkAccelerationStructureKHR> &tlas) {
        vkh::Descriptor &descriptor = getDescriptor(SET_INPUTS);
        descriptor.get<vkh::ExternShaderStorage>(0, 4).context = farTrees;
        descriptor.get<vkh::ExternAccelerationStructure>(0, 0).handles = tlas;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void GPCFarTrees::cmdRender(const VkCommandBuffer cbh, const uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) {
        if (!enabled) return;
        pipeline->cmdBindAll(cbh, specializationIndex, frameIndex, std::move(descIndices));
        cmdPushAll(cbh);

        // one strip per impostor
        for (const Run &run: visibleRuns(getScene())) vkCmdDraw(cbh, 4, run.count, 0, run.first);
    }

    namespace {
        /** Whether a box (m, relative to the camera) lies outside one of the sides of the picture. */
        bool outsidePicture(const ScenePush &scene, const glm::vec3 low, const glm::vec3 high) {
            std::array<uint32_t, 5> beyond = {};
            for (uint32_t i = 0; i < 8; ++i) {
                const glm::vec4 p = scene.viewProj * glm::vec4(i & 1 ? high.x : low.x, i & 4 ? high.y : low.y, i & 2 ? high.z : low.z, 1.0f);
                beyond[0] += p.x > p.w;
                beyond[1] += p.x < -p.w;
                beyond[2] += p.y > p.w;
                beyond[3] += p.y < -p.w;
                beyond[4] += p.w < 0.0f;
            }
            return std::ranges::find(beyond, 8) != beyond.end();
        }
    } // namespace

    std::vector<GPCFarTrees::Run> GPCFarTrees::visibleRuns(const ScenePush &scene) {
        constexpr int32_t BLOCKS = SIDE / BLOCK;
        constexpr float LOWEST = -300.0f, HIGHEST = 16000.0f;
        const glm::dvec3 camera = glm::dvec3(glm::ivec3(scene.cameraChunk)) * static_cast<double>(Constants::CHUNK_SIZE0) +
                                  glm::dvec3(scene.cameraFrac);

        const auto outside = [&](const glm::vec2 low, const glm::vec2 high) {
            const float base = static_cast<float>(camera.y);
            return outsidePicture(scene, glm::vec3(low.x, LOWEST - base, low.y), glm::vec3(high.x, HIGHEST - base, high.y));
        };
        std::vector<Run> runs;
        for (uint32_t band = 0; band < BANDS; ++band) {
            const float cell = CELL0 * static_cast<float>(1u << band);
            const float inner = band == 0 ? IMPOSTORS_FROM : BAND_INNER * static_cast<float>(1u << band) * 0.95f;
            const float outer = 2.0f * BAND_INNER * static_cast<float>(1u << band) * 1.05f;
            const glm::vec2 offset = glm::vec2(glm::floor(glm::dvec2(camera.x, camera.z) / static_cast<double>(cell)) * static_cast<double>(cell) -
                                               glm::dvec2(camera.x, camera.z));
            for (int32_t i = 0; i < BLOCKS * BLOCKS; ++i) {
                // the trees reach beyond their cells, and the shader finds the cell of the camera with less precision
                const float margin = 2.0f * cell;
                const glm::vec2 corner = offset + glm::vec2(i % BLOCKS * static_cast<int32_t>(BLOCK) - static_cast<int32_t>(SIDE) / 2,
                                                            i / BLOCKS * static_cast<int32_t>(BLOCK) - static_cast<int32_t>(SIDE) / 2) * cell;
                const glm::vec2 low = corner - margin, high = corner + static_cast<float>(BLOCK) * cell + margin;
                const float nearest = glm::length(glm::max(glm::max(low, -high), 0.0f));
                const float farthest = glm::length(glm::max(-low, high));
                const uint32_t first = band * SIDE * SIDE + static_cast<uint32_t>(i) * BLOCK * BLOCK;
                if (nearest < outer && farthest > inner && !outside(low, high)) {
                    if (!runs.empty() && runs.back().first + runs.back().count == first) runs.back().count += BLOCK * BLOCK;
                    else runs.push_back({first, BLOCK * BLOCK});
                }
            }
        }
        return runs;
    }

    // ---------------- far terrain ----------------

    void GPCFarTerrain::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::DescriptorManager manager;
        SurfaceCache::get().appendInputs(manager, 0, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT);
        appendUniqueDescriptor(SET_INPUTS, descriptors, std::move(manager));
    }

    void GPCFarTerrain::bindSurface() {
        vkh::Descriptor &descriptor = getDescriptor(SET_INPUTS);
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void GPCFarTerrain::cmdRender(const VkCommandBuffer cbh, const uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) {
        // under water and in rock nothing of it is seen
        const auto flags = static_cast<uint32_t>(getScene().params.z);
        if (!enabled || (flags & (CAMERA_IN_WATER | CAMERA_IN_ROCK)) != 0) return;
        pipeline->cmdBindAll(cbh, specializationIndex, frameIndex, std::move(descIndices));
        cmdPushAll(cbh);
        for (const uint32_t first: visibleBlocks(getScene())) vkCmdDraw(cbh, 2 * (BLOCK + 1), BLOCK, 0, first);
    }

    std::vector<uint32_t> GPCFarTerrain::visibleBlocks(const ScenePush &scene) {
        // m, the farthest ground lies lower by the curvature of the Earth (far_terrain.vert)
        constexpr float LOWEST = -6000.0f, HIGHEST = 16000.0f;
        const glm::ivec2 camera = glm::ivec2(scene.cameraChunk.x, scene.cameraChunk.z) * static_cast<int32_t>(Constants::CHUNK_SIZE0) +
                                  glm::ivec2(glm::floor(glm::vec2(scene.cameraFrac.x, scene.cameraFrac.z)));
        const float height = static_cast<float>(scene.cameraChunk.y) * static_cast<float>(Constants::CHUNK_SIZE0) + scene.cameraFrac.y;

        // among the chunks, where hardly anything of it is seen, one level is enough (detailLevel)
        const float detail = static_cast<float>(static_cast<uint32_t>(scene.params.x) >> 16) * 64.0f;
        const int32_t finest = std::max(static_cast<int32_t>(std::ceil(std::log2(detail / 256.0f))), 0);

        struct Square {
            glm::ivec2 low, high;

            // m from the camera to its nearest and its farthest point, along the farther axis
            [[nodiscard]] int32_t nearest() const {
                const glm::ivec2 d = glm::max(glm::max(low, -high), glm::ivec2(0));
                return std::max(d.x, d.y);
            }
            [[nodiscard]] int32_t farthest() const {
                const glm::ivec2 d = glm::max(-low, high);
                return std::max(d.x, d.y);
            }
        };
        std::vector<uint32_t> blocks;
        for (int32_t level = finest; level < SurfaceCache::LEVELS; ++level) {
            const int32_t size = BLOCK << level, reach = LEVEL_REACH << level;
            const bool last = level == SurfaceCache::LEVELS - 1;
            const glm::ivec2 own = {camera.x >> level >> 5, camera.y >> level >> 5};
            for (int32_t i = 0; i < 32 * 32; ++i) {
                const glm::ivec2 offset = {i / 32 - 16, i % 32 - 16};
                const glm::ivec2 place = own + offset;
                const Square block = {place * size - camera, (place + 1) * size - camera};
                const glm::ivec2 pair = {place.x >> 1, place.y >> 1};
                const Square parent = {pair * (2 * size) - camera, (pair + 1) * (2 * size) - camera};

                // the block of the next level that holds it is too close to be drawn, itself it is not
                const bool drawn = last ? block.farthest() <= LEVEL_LIMIT << level : parent.nearest() < reach;
                if (!drawn || (level > finest && block.nearest() < reach / 2) ||
                    outsidePicture(scene, glm::vec3(block.low.x, LOWEST - height, block.low.y), glm::vec3(block.high.x, HIGHEST - height, block.high.y))) {
                    continue;
                }
                blocks.push_back(static_cast<uint32_t>(level << 15 | (offset.x + 16) << 10 | (offset.y + 16) << 5));
            }
        }
        return blocks;
    }

    // ---------------- lava ----------------

    void GPCLava::cmdRender(const VkCommandBuffer cbh, const uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) {
        pipeline->cmdBindAll(cbh, specializationIndex, frameIndex, std::move(descIndices));
        cmdPushAll(cbh);
        cmdDrawNonIndexed(cbh, 6);
    }

    // ---------------- vegetation ----------------

    void GPCVegetation::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::DescriptorManager manager;
        manager.appendExternSSBO(0, VK_SHADER_STAGE_VERTEX_BIT,
                                 std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        manager.appendExternSSBO(1, VK_SHADER_STAGE_VERTEX_BIT,
                                 std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        manager.appendAccelerationStructure(2, VK_SHADER_STAGE_FRAGMENT_BIT,
                                            std::make_unique<vkh::ExternAccelerationStructure>());
        for (const uint32_t binding: {3u, 4u}) { // unused here: keeps the layout of the grass pipeline (same fragment shader)
            manager.appendExternSSBO(binding, VK_SHADER_STAGE_VERTEX_BIT,
                                     std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        }
        appendSurfaceInputs(manager, 5);
        SurfaceCache::get().appendInputs(manager, 8, VK_SHADER_STAGE_FRAGMENT_BIT);
        manager.appendExternSSBO(11, VK_SHADER_STAGE_FRAGMENT_BIT, std::make_unique<vkh::ExternShaderStorage>(MammalBuffer::get().getShades()));
        appendUniqueDescriptor(SET_VEGETATION, descriptors, std::move(manager));
    }

    void GPCVegetation::bindBuffers(const vkh::BufferContext &vertices, const vkh::BufferContext &indices,
                                    const vkh::BufferContext &instances,
                                    const std::vector<VkAccelerationStructureKHR> &tlas) {
        indexBuffer = &indices;
        vkh::Descriptor &descriptor = getDescriptor(SET_VEGETATION);
        descriptor.get<vkh::ExternShaderStorage>(0, 0).context = vertices;
        descriptor.get<vkh::ExternShaderStorage>(0, 1).context = instances;
        descriptor.get<vkh::ExternAccelerationStructure>(0, 2).handles = tlas;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void GPCVegetation::cmdRender(const VkCommandBuffer cbh, const uint32_t frameIndex,
                                  vkh::DescIndexPicker &&descIndices) {
        if (indexBuffer == nullptr || draws.empty()) {
            return;
        }
        pipeline->cmdBindAll(cbh, specializationIndex, frameIndex, std::move(descIndices));
        cmdPushAll(cbh);
        cmdBindIndexBuffer(cbh, *indexBuffer, 0, VK_INDEX_TYPE_UINT32);
        for (const Draw &d: draws) {
            vkCmdDrawIndexed(cbh, d.indexCount, d.instanceCount, d.firstIndex, d.vertexOffset, d.firstInstance);
        }
    }

    // ---------------- grass ----------------

    void GPCGrass::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::DescriptorManager manager;
        for (const uint32_t binding: {0u, 1u}) {
            manager.appendExternSSBO(binding, VK_SHADER_STAGE_VERTEX_BIT,
                                     std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        }
        manager.appendAccelerationStructure(2, VK_SHADER_STAGE_FRAGMENT_BIT,
                                            std::make_unique<vkh::ExternAccelerationStructure>());
        for (const uint32_t binding: {3u, 4u}) {
            manager.appendExternSSBO(binding, VK_SHADER_STAGE_VERTEX_BIT,
                                     std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        }
        appendSurfaceInputs(manager, 5);
        SurfaceCache::get().appendInputs(manager, 8, VK_SHADER_STAGE_FRAGMENT_BIT);
        manager.appendExternSSBO(11, VK_SHADER_STAGE_VERTEX_BIT, std::make_unique<vkh::ExternShaderStorage>(MammalBuffer::get().getShades()));
        appendUniqueDescriptor(SET_GRASS, descriptors, std::move(manager));
    }

    void GPCGrass::bindBuffers(const vkh::BufferContext &variants, const vkh::BufferContext &tufts,
                               const vkh::BufferContext &slotChunks, const vkh::BufferContext &visible,
                               const vkh::BufferContext &commandBuffer,
                               const std::vector<VkAccelerationStructureKHR> &tlas) {
        commands = &commandBuffer;
        vkh::Descriptor &descriptor = getDescriptor(SET_GRASS);
        descriptor.get<vkh::ExternShaderStorage>(0, 0).context = variants;
        descriptor.get<vkh::ExternShaderStorage>(0, 1).context = tufts;
        descriptor.get<vkh::ExternAccelerationStructure>(0, 2).handles = tlas;
        descriptor.get<vkh::ExternShaderStorage>(0, 3).context = slotChunks;
        descriptor.get<vkh::ExternShaderStorage>(0, 4).context = visible;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void GPCGrass::cmdRender(const VkCommandBuffer cbh, const uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) {
        if (commands == nullptr) {
            return;
        }
        pipeline->cmdBindAll(cbh, specializationIndex, frameIndex, std::move(descIndices));
        cmdPushAll(cbh);
        vkCmdDrawIndirect(cbh, commands->buffer, commandOffset, 1, sizeof(VkDrawIndirectCommand));
    }

    // ---------------- volumetric ----------------

    void GPCVolumetric::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::Sampler &nearest = pickFromGlobalRepository<vkh::GlobalSamplerRepo, vkh::Sampler &>(samplerInfo(VK_FILTER_NEAREST));
        auto depth = std::make_unique<vkh::CombinedImageSampler>(wc.core, nearest, true);
        depth->setImageContextMF(wc.getSharedImageContext().getImageContextMF(SharedImageIndices::MF_SCENE_DEPTH));
        vkh::DescriptorManager manager;
        manager.appendCombinedImgSampler(0, VK_SHADER_STAGE_FRAGMENT_BIT, std::move(depth));
        manager.appendAccelerationStructure(1, VK_SHADER_STAGE_FRAGMENT_BIT,
                                            std::make_unique<vkh::ExternAccelerationStructure>());
        SurfaceCache::get().appendInputs(manager, 2, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT);
        appendUniqueDescriptor(SET_INPUTS, descriptors, std::move(manager));
    }

    void GPCVolumetric::bindTlas(const std::vector<VkAccelerationStructureKHR> &tlas) {
        tlasHandles = tlas;
        writeAll();
    }

    void GPCVolumetric::renderContextRefreshed() {
        if (!tlasHandles.empty()) {
            writeAll(); // the depth image is recreated on resize / render scale changes
        }
    }

    void GPCVolumetric::writeAll() {
        vkh::Descriptor &descriptor = getDescriptor(SET_INPUTS);
        descriptor.get<vkh::CombinedImageSampler>(0, 0).setImageContextMF(
                wc.getSharedImageContext().getImageContextMF(SharedImageIndices::MF_SCENE_DEPTH));
        descriptor.get<vkh::ExternAccelerationStructure>(0, 1).handles = tlasHandles;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void GPCVolumetric::cmdRender(const VkCommandBuffer cbh, const uint32_t frameIndex,
                                  vkh::DescIndexPicker &&descIndices) {
        pipeline->cmdBindAll(cbh, specializationIndex, frameIndex, std::move(descIndices));
        cmdPushAll(cbh);
        cmdDrawNonIndexed(cbh, 3);
    }

    // ---------------- sky ----------------

    void GPCSky::cmdRender(const VkCommandBuffer cbh, const uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) {
        pipeline->cmdBindAll(cbh, specializationIndex, frameIndex, std::move(descIndices));
        cmdPushAll(cbh);
        cmdDrawNonIndexed(cbh, 3);
    }

    // ---------------- present ----------------

    namespace {
        struct PresentInput {
            uint32_t image;
            VkFilter filter;
        };

        // index = binding; the buffers follow after them
        constexpr std::array<PresentInput, 4> PRESENT_INPUTS = {{{SharedImageIndices::MF_TAA, VK_FILTER_LINEAR},
                                                                 {SharedImageIndices::MF_BLOOM_UP_1, VK_FILTER_LINEAR},
                                                                 {SharedImageIndices::MF_SCENE_DEPTH, VK_FILTER_NEAREST},

                                                                 // 1/8 of the frame: behind the menu
                                                                 {SharedImageIndices::MF_BLOOM_UP_1 + 2, VK_FILTER_LINEAR}}};
        constexpr auto PRESENT_EXPOSURE = static_cast<uint32_t>(PRESENT_INPUTS.size());
        constexpr uint32_t PRESENT_FRAMES = PRESENT_EXPOSURE + 1;
    } // namespace

    void GPCPresent::configurePushConstant(vkh::PipelineLayoutManager &manager) {
        vkh::HostDataObjectManager host;
        host.reserve<PresentPush>(PUSH_PRESENT);
        presentPush = std::make_unique<vkh::PushConstant>(VK_SHADER_STAGE_FRAGMENT_BIT, std::move(host));
        manager.appendPushConstantManager(presentPush.get());
    }

    void GPCPresent::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::Sampler &linear = pickFromGlobalRepository<vkh::GlobalSamplerRepo, vkh::Sampler &>(samplerInfo(VK_FILTER_LINEAR));
        vkh::Sampler &nearest = pickFromGlobalRepository<vkh::GlobalSamplerRepo, vkh::Sampler &>(samplerInfo(VK_FILTER_NEAREST));
        auto &shared = wc.getSharedImageContext();
        vkh::DescriptorManager manager;
        for (uint32_t i = 0; i < PRESENT_INPUTS.size(); ++i) {
            const auto &[image, filter] = PRESENT_INPUTS[i];
            auto sampler = std::make_unique<vkh::CombinedImageSampler>(wc.core, filter == VK_FILTER_LINEAR ? linear : nearest, true);
            sampler->setImageContextMF(shared.getImageContextMF(image));
            manager.appendCombinedImgSampler(i, VK_SHADER_STAGE_FRAGMENT_BIT, std::move(sampler));
        }
        for (const uint32_t binding: {PRESENT_EXPOSURE, PRESENT_FRAMES}) {
            manager.appendExternSSBO(binding, VK_SHADER_STAGE_FRAGMENT_BIT,
                                     std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        }
        appendUniqueDescriptor(SET_SCENE, descriptors, std::move(manager));
    }

    void GPCPresent::bindExposure(const vkh::BufferContext &buffer) {
        exposure = &buffer;
        writeAll();
    }

    void GPCPresent::renderContextRefreshed() { writeAll(); }

    void GPCPresent::writeAll() {
        // shared images are recreated on resize: re-point the samplers and rewrite both frames
        vkh::Descriptor &descriptor = getDescriptor(SET_SCENE);
        auto &shared = wc.getSharedImageContext();
        for (uint32_t i = 0; i < PRESENT_INPUTS.size(); ++i) {
            descriptor.get<vkh::CombinedImageSampler>(0, i).setImageContextMF(shared.getImageContextMF(PRESENT_INPUTS[i].image));
        }
        if (exposure != nullptr) descriptor.get<vkh::ExternShaderStorage>(0, PRESENT_EXPOSURE).context = *exposure;
        if (frames != nullptr) descriptor.get<vkh::ExternShaderStorage>(0, PRESENT_FRAMES).context = *frames;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    // ---------------- clouds ----------------

    namespace {
        /** The other frame-in-flight images: frame i samples image 1 - i (the previous frame's output). */
        vkh::MultiframeImageContext swapped(const vkh::MultiframeImageContext &images) {
            vkh::MultiframeImageContext result = images;
            if (result.size() == 2) std::swap(result[0], result[1]);
            return result;
        }
    } // namespace

    void GPCClouds::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::Sampler &nearest = pickFromGlobalRepository<vkh::GlobalSamplerRepo, vkh::Sampler &>(samplerInfo(VK_FILTER_NEAREST));
        auto depth = std::make_unique<vkh::CombinedImageSampler>(wc.core, nearest, true);
        depth->setImageContextMF(wc.getSharedImageContext().getImageContextMF(SharedImageIndices::MF_SCENE_DEPTH));
        vkh::DescriptorManager manager;
        manager.appendCombinedImgSampler(0, VK_SHADER_STAGE_FRAGMENT_BIT, std::move(depth));
        SurfaceCache::get().appendInputs(manager, 1, VK_SHADER_STAGE_FRAGMENT_BIT);
        const uint32_t previous[] = {SharedImageIndices::MF_CLOUDS, SharedImageIndices::MF_SCENE_DEPTH};
        for (uint32_t i = 0; i < 2; ++i) {
            auto sampler = std::make_unique<vkh::CombinedImageSampler>(wc.core, nearest, true);
            sampler->setImageContextMF(swapped(wc.getSharedImageContext().getImageContextMF(previous[i])));
            manager.appendCombinedImgSampler(4 + i, VK_SHADER_STAGE_FRAGMENT_BIT, std::move(sampler));
        }
        manager.appendExternSSBO(6, VK_SHADER_STAGE_FRAGMENT_BIT,
                                 std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        manager.appendExternSSBO(7, VK_SHADER_STAGE_FRAGMENT_BIT,
                                 std::make_unique<vkh::ExternShaderStorage>(VolcanicSmoke::get().getBuffer()));
        appendUniqueDescriptor(SET_INPUTS, descriptors, std::move(manager));
    }

    void GPCClouds::writeAll() {
        vkh::Descriptor &descriptor = getDescriptor(SET_INPUTS);
        auto &shared = wc.getSharedImageContext();
        const vkh::MultiframeImageContext &depth = shared.getImageContextMF(SharedImageIndices::MF_SCENE_DEPTH);
        descriptor.get<vkh::CombinedImageSampler>(0, 0).setImageContextMF(depth);
        descriptor.get<vkh::CombinedImageSampler>(0, 4).setImageContextMF(swapped(shared.getImageContextMF(SharedImageIndices::MF_CLOUDS)));
        descriptor.get<vkh::CombinedImageSampler>(0, 5).setImageContextMF(swapped(depth));
        if (frames != nullptr) descriptor.get<vkh::ExternShaderStorage>(0, 6).context = *frames;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void GPCClouds::cmdRender(const VkCommandBuffer cbh, const uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) {
        pipeline->cmdBindAll(cbh, specializationIndex, frameIndex, std::move(descIndices));
        cmdPushAll(cbh);

        // the push constant is full: the first instance carries the slot of the frame data
        cmdDrawNonIndexed(cbh, 3, 1, 0, frameIndex);
    }

    // ---------------- TAA ----------------

    void GPCTaa::configurePushConstant(vkh::PipelineLayoutManager &manager) {
        vkh::HostDataObjectManager host;
        host.reserve<glm::uvec4>(PUSH_SLOT);
        push = std::make_unique<vkh::PushConstant>(VK_SHADER_STAGE_FRAGMENT_BIT, std::move(host));
        manager.appendPushConstantManager(push.get());
    }

    void GPCTaa::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::Sampler &linear = pickFromGlobalRepository<vkh::GlobalSamplerRepo, vkh::Sampler &>(samplerInfo(VK_FILTER_LINEAR));
        vkh::Sampler &nearest = pickFromGlobalRepository<vkh::GlobalSamplerRepo, vkh::Sampler &>(samplerInfo(VK_FILTER_NEAREST));
        auto &shared = wc.getSharedImageContext();
        vkh::DescriptorManager manager;
        const std::pair<uint32_t, bool> inputs[] = {{SharedImageIndices::MF_SCENE_COLOR, false},
                                                    {SharedImageIndices::MF_VOLUMETRIC, true},
                                                    {SharedImageIndices::MF_CLOUDS, true},
                                                    {SharedImageIndices::MF_SCENE_DEPTH, false}};
        for (uint32_t i = 0; i < 4; ++i) {
            auto sampler = std::make_unique<vkh::CombinedImageSampler>(wc.core, inputs[i].second ? linear : nearest, true);
            sampler->setImageContextMF(shared.getImageContextMF(inputs[i].first));
            manager.appendCombinedImgSampler(i, VK_SHADER_STAGE_FRAGMENT_BIT, std::move(sampler));
        }
        auto history = std::make_unique<vkh::CombinedImageSampler>(wc.core, linear, true);
        history->setImageContextMF(swapped(shared.getImageContextMF(SharedImageIndices::MF_TAA)));
        manager.appendCombinedImgSampler(4, VK_SHADER_STAGE_FRAGMENT_BIT, std::move(history));
        manager.appendExternSSBO(5, VK_SHADER_STAGE_FRAGMENT_BIT,
                                 std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        auto flow = std::make_unique<vkh::CombinedImageSampler>(wc.core, nearest, true);
        flow->setImageContextMF(shared.getImageContextMF(SharedImageIndices::MF_FLOW));
        manager.appendCombinedImgSampler(6, VK_SHADER_STAGE_FRAGMENT_BIT, std::move(flow));
        appendUniqueDescriptor(SET_INPUTS, descriptors, std::move(manager));
    }

    void GPCTaa::writeAll() {
        vkh::Descriptor &descriptor = getDescriptor(SET_INPUTS);
        auto &shared = wc.getSharedImageContext();
        const uint32_t images[] = {SharedImageIndices::MF_SCENE_COLOR, SharedImageIndices::MF_VOLUMETRIC,
                                   SharedImageIndices::MF_CLOUDS, SharedImageIndices::MF_SCENE_DEPTH};
        for (uint32_t i = 0; i < 4; ++i) descriptor.get<vkh::CombinedImageSampler>(0, i).setImageContextMF(shared.getImageContextMF(images[i]));
        descriptor.get<vkh::CombinedImageSampler>(0, 4).setImageContextMF(swapped(shared.getImageContextMF(SharedImageIndices::MF_TAA)));
        descriptor.get<vkh::CombinedImageSampler>(0, 6).setImageContextMF(shared.getImageContextMF(SharedImageIndices::MF_FLOW));
        if (frames != nullptr) descriptor.get<vkh::ExternShaderStorage>(0, 5).context = *frames;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    // ---------------- post inputs (bloom) ----------------

    void GPCPostInputs::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::Sampler &linear = pickFromGlobalRepository<vkh::GlobalSamplerRepo, vkh::Sampler &>(samplerInfo(VK_FILTER_LINEAR));
        vkh::DescriptorManager manager;
        for (uint32_t i = 0; i < inputs.size(); ++i) {
            auto sampler = std::make_unique<vkh::CombinedImageSampler>(wc.core, linear, true);
            sampler->setImageContextMF(wc.getSharedImageContext().getImageContextMF(inputs[i]));
            manager.appendCombinedImgSampler(i, VK_SHADER_STAGE_FRAGMENT_BIT, std::move(sampler));
        }
        appendUniqueDescriptor(SET_INPUTS, descriptors, std::move(manager));
    }

    void GPCPostInputs::renderContextRefreshed() {
        vkh::Descriptor &descriptor = getDescriptor(SET_INPUTS);
        for (uint32_t i = 0; i < inputs.size(); ++i) {
            descriptor.get<vkh::CombinedImageSampler>(0, i).setImageContextMF(wc.getSharedImageContext().getImageContextMF(inputs[i]));
        }
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    // ---------------- particles ----------------

    void GPCFallingWater::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::DescriptorManager manager;
        manager.appendExternSSBO(0, VK_SHADER_STAGE_VERTEX_BIT,
                                 std::make_unique<vkh::ExternShaderStorage>(FallingWater::get().getBuffer()));
        manager.appendAccelerationStructure(1, VK_SHADER_STAGE_VERTEX_BIT, std::make_unique<vkh::ExternAccelerationStructure>());
        SurfaceCache::get().appendInputs(manager, 2, VK_SHADER_STAGE_VERTEX_BIT);
        appendUniqueDescriptor(SET_FALLING, descriptors, std::move(manager));
    }

    void GPCFallingWater::bindTlas(const std::vector<VkAccelerationStructureKHR> &tlas) {
        vkh::Descriptor &descriptor = getDescriptor(SET_FALLING);
        descriptor.get<vkh::ExternAccelerationStructure>(0, 1).handles = tlas;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void GPCFallingWater::cmdRender(const VkCommandBuffer cbh, const uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) {
        const FallingWater &places = FallingWater::get();
        if (places.getFalls() + places.getSurf() + places.getSnowFalls() == 0) return;
        pipeline->cmdBindAll(cbh, specializationIndex, frameIndex, std::move(descIndices));
        cmdPushAll(cbh);
        if (places.getFalls() > 0) vkCmdDraw(cbh, SHEET_VERTICES + PUFF_VERTICES, places.getFalls(), 0, places.getFirst());
        if (places.getSurf() > 0) vkCmdDraw(cbh, PUFF_VERTICES, places.getSurf(), SHEET_VERTICES, places.getFirst() + places.getFalls());
        if (places.getSnowFalls() > 0) vkCmdDraw(cbh, SNOW_VERTICES, places.getSnowFalls(), SHEET_VERTICES, places.getFirst() + FallingWater::MAX_PLACES);
    }

    void GPCWisps::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::DescriptorManager manager;
        manager.appendExternSSBO(0, VK_SHADER_STAGE_VERTEX_BIT, std::make_unique<vkh::ExternShaderStorage>(WispBuffer::get().getBuffer()));
        manager.appendAccelerationStructure(1, VK_SHADER_STAGE_VERTEX_BIT, std::make_unique<vkh::ExternAccelerationStructure>());
        appendUniqueDescriptor(SET_WISPS, descriptors, std::move(manager));
    }

    void GPCWisps::bindTlas(const std::vector<VkAccelerationStructureKHR> &tlas) {
        vkh::Descriptor &descriptor = getDescriptor(SET_WISPS);
        descriptor.get<vkh::ExternAccelerationStructure>(0, 1).handles = tlas;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void GPCWisps::cmdRender(const VkCommandBuffer cbh, const uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) {
        const WispBuffer &wisps = WispBuffer::get();
        if (wisps.getCount() == 0) return;
        pipeline->cmdBindAll(cbh, specializationIndex, frameIndex, std::move(descIndices));
        cmdPushAll(cbh);
        vkCmdDraw(cbh, 6, wisps.getCount(), 0, wisps.getFirst());
    }

    void GPCAnimals::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        const AnimalBuffer &animals = AnimalBuffer::get();
        vkh::DescriptorManager manager;
        manager.appendExternSSBO(0, VK_SHADER_STAGE_VERTEX_BIT, std::make_unique<vkh::ExternShaderStorage>(animals.getInstances()));
        manager.appendExternSSBO(1, VK_SHADER_STAGE_VERTEX_BIT, std::make_unique<vkh::ExternShaderStorage>(animals.getVertices()));
        manager.appendAccelerationStructure(2, VK_SHADER_STAGE_FRAGMENT_BIT, std::make_unique<vkh::ExternAccelerationStructure>());
        appendSurfaceInputs(manager, 3);
        SurfaceCache::get().appendInputs(manager, 6, VK_SHADER_STAGE_FRAGMENT_BIT);
        appendUniqueDescriptor(SET_ANIMALS, descriptors, std::move(manager));
    }

    void GPCAnimals::bindTlas(const std::vector<VkAccelerationStructureKHR> &tlas) {
        vkh::Descriptor &descriptor = getDescriptor(SET_ANIMALS);
        descriptor.get<vkh::ExternAccelerationStructure>(0, 2).handles = tlas;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void GPCAnimals::cmdRender(const VkCommandBuffer cbh, const uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) {
        const auto &draws = AnimalBuffer::get().getDraws();
        if (std::ranges::all_of(draws, [](const AnimalBuffer::Draw &draw) { return draw.count == 0; })) return;
        pipeline->cmdBindAll(cbh, specializationIndex, frameIndex, std::move(descIndices));
        cmdPushAll(cbh);
        for (const AnimalBuffer::Draw &draw: draws) {
            if (draw.count > 0) vkCmdDraw(cbh, draw.vertices.count, draw.count, draw.vertices.first, draw.first);
        }
    }

    void GPCMammals::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        const MammalBuffer &mammals = MammalBuffer::get();
        vkh::DescriptorManager manager;
        manager.appendExternSSBO(0, VK_SHADER_STAGE_VERTEX_BIT, std::make_unique<vkh::ExternShaderStorage>(mammals.getInstances()));
        manager.appendExternSSBO(1, VK_SHADER_STAGE_VERTEX_BIT, std::make_unique<vkh::ExternShaderStorage>(mammals.getVertices()));
        manager.appendAccelerationStructure(2, VK_SHADER_STAGE_FRAGMENT_BIT, std::make_unique<vkh::ExternAccelerationStructure>());
        appendSurfaceInputs(manager, 3);
        SurfaceCache::get().appendInputs(manager, 6, VK_SHADER_STAGE_FRAGMENT_BIT);
        manager.appendExternSSBO(9, VK_SHADER_STAGE_VERTEX_BIT, std::make_unique<vkh::ExternShaderStorage>(mammals.getBones()));
        appendUniqueDescriptor(SET_MAMMALS, descriptors, std::move(manager));
    }

    void GPCMammals::bindTlas(const std::vector<VkAccelerationStructureKHR> &tlas) {
        vkh::Descriptor &descriptor = getDescriptor(SET_MAMMALS);
        descriptor.get<vkh::ExternAccelerationStructure>(0, 2).handles = tlas;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void GPCMammals::cmdRender(const VkCommandBuffer cbh, const uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) {
        const MammalBuffer &mammals = MammalBuffer::get();
        if (mammals.getDraws().empty()) return;
        pipeline->cmdBindAll(cbh, specializationIndex, frameIndex, std::move(descIndices));
        cmdPushAll(cbh);
        cmdBindIndexBuffer(cbh, mammals.getIndices(), 0, VK_INDEX_TYPE_UINT32);
        for (const MammalBuffer::Draw &draw: mammals.getDraws()) {
            vkCmdDrawIndexed(cbh, draw.body.indices, draw.count, draw.body.firstIndex, static_cast<int32_t>(draw.body.firstVertex), draw.first);
        }
    }

    void GPCLightning::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::DescriptorManager manager;
        manager.appendExternSSBO(0, VK_SHADER_STAGE_VERTEX_BIT,
                                 std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        appendUniqueDescriptor(SET_FRAMES, descriptors, std::move(manager));
    }

    void GPCLightning::bindFrames(const vkh::BufferContext &buffer) {
        frames = &buffer;
        vkh::Descriptor &descriptor = getDescriptor(SET_FRAMES);
        descriptor.get<vkh::ExternShaderStorage>(0, 0).context = *frames;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void GPCLightning::cmdRender(const VkCommandBuffer cbh, const uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) {
        if (!visible) return;
        pipeline->cmdBindAll(cbh, specializationIndex, frameIndex, std::move(descIndices));
        cmdPushAll(cbh);

        // the instance is the slot of the frame data
        vkCmdDraw(cbh, VERTICES, 1, 0, frameIndex);
    }

    void GPCParticles::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::DescriptorManager manager;
        manager.appendAccelerationStructure(0, VK_SHADER_STAGE_VERTEX_BIT, std::make_unique<vkh::ExternAccelerationStructure>());
        SurfaceCache::get().appendInputs(manager, 1, VK_SHADER_STAGE_VERTEX_BIT);
        appendUniqueDescriptor(SET_PARTICLES, descriptors, std::move(manager));
    }

    void GPCParticles::bindTlas(const std::vector<VkAccelerationStructureKHR> &tlas) {
        vkh::Descriptor &descriptor = getDescriptor(SET_PARTICLES);
        descriptor.get<vkh::ExternAccelerationStructure>(0, 0).handles = tlas;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void GPCParticles::cmdRender(const VkCommandBuffer cbh, const uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) {
        if (!enabled) return;
        pipeline->cmdBindAll(cbh, specializationIndex, frameIndex, std::move(descIndices));
        cmdPushAll(cbh);
        vkCmdDraw(cbh, PARTICLES * 6, 1, 0, 0);
        vkCmdDraw(cbh, PRECIP_PARTICLES * 6, 1, 0, 1); // rain / snow (the shader drops them when it is dry)

        // from the crowns after the rain (as well)
        vkCmdDraw(cbh, DRIPS * 6, 1, 0, 2);
    }

    void GPCFallingLeaves::cmdRender(const VkCommandBuffer cbh, const uint32_t frameIndex, vkh::DescIndexPicker &&descIndices) {
        if (!enabled) return;
        pipeline->cmdBindAll(cbh, specializationIndex, frameIndex, std::move(descIndices));
        cmdPushAll(cbh);
        vkCmdDraw(cbh, LEAVES * 6, 1, 0, 0);

        // on the water
        vkCmdDraw(cbh, FLOATING * 6, 1, 0, 1);
    }

    // ---------------- GI probe update ----------------

    void CPCGiUpdate::configurePushConstant(vkh::PipelineLayoutManager &manager) {
        vkh::HostDataObjectManager host;
        host.reserve<ScenePush>(PUSH_SCENE);
        scenePush = std::make_unique<vkh::PushConstant>(VK_SHADER_STAGE_COMPUTE_BIT, std::move(host));
        manager.appendPushConstantManager(scenePush.get());
    }

    void CPCGiUpdate::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::DescriptorManager manager;
        manager.appendExternSSBO(0, VK_SHADER_STAGE_COMPUTE_BIT,
                                 std::make_unique<vkh::ExternShaderStorage>(GiVolume::get().getBuffer()));
        manager.appendAccelerationStructure(1, VK_SHADER_STAGE_COMPUTE_BIT, std::make_unique<vkh::ExternAccelerationStructure>());
        for (const uint32_t binding: {2u, 3u, 4u}) {
            manager.appendExternSSBO(binding, VK_SHADER_STAGE_COMPUTE_BIT,
                                     std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        }
        SurfaceCache::get().appendInputs(manager, 5, VK_SHADER_STAGE_COMPUTE_BIT);
        appendUniqueDescriptor(SET_INPUTS, descriptors, std::move(manager));
    }

    void CPCGiUpdate::bindBuffers(const vkh::BufferContext &vertexPool, const vkh::BufferContext &indexPool,
                                  const vkh::BufferContext &chunkTable, const std::vector<VkAccelerationStructureKHR> &tlas) {
        vkh::Descriptor &descriptor = getDescriptor(SET_INPUTS);
        descriptor.get<vkh::ExternAccelerationStructure>(0, 1).handles = tlas;
        descriptor.get<vkh::ExternShaderStorage>(0, 2).context = vertexPool;
        descriptor.get<vkh::ExternShaderStorage>(0, 3).context = indexPool;
        descriptor.get<vkh::ExternShaderStorage>(0, 4).context = chunkTable;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
        bound = true;
    }

    // ---------------- exposure ----------------

    void CPCExposure::configurePushConstant(vkh::PipelineLayoutManager &manager) {
        vkh::HostDataObjectManager host;
        host.reserve<ExposureParams>(PUSH_PARAMS);
        paramsPush = std::make_unique<vkh::PushConstant>(VK_SHADER_STAGE_COMPUTE_BIT, std::move(host));
        manager.appendPushConstantManager(paramsPush.get());
    }

    void CPCExposure::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::Sampler &linear = pickFromGlobalRepository<vkh::GlobalSamplerRepo, vkh::Sampler &>(samplerInfo(VK_FILTER_LINEAR));
        auto sampler = std::make_unique<vkh::CombinedImageSampler>(wc.core, linear, true);
        sampler->setImageContextMF(wc.getSharedImageContext().getImageContextMF(SOURCE));
        vkh::DescriptorManager manager;
        manager.appendCombinedImgSampler(0, VK_SHADER_STAGE_COMPUTE_BIT, std::move(sampler));
        manager.appendExternSSBO(1, VK_SHADER_STAGE_COMPUTE_BIT,
                                 std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        appendUniqueDescriptor(SET_INPUTS, descriptors, std::move(manager));
    }

    void CPCExposure::writeAll() {
        vkh::Descriptor &descriptor = getDescriptor(SET_INPUTS);
        descriptor.get<vkh::CombinedImageSampler>(0, 0).setImageContextMF(wc.getSharedImageContext().getImageContextMF(SOURCE));
        if (state != nullptr) descriptor.get<vkh::ExternShaderStorage>(0, 1).context = *state;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    // ---------------- DLSS inputs ----------------

    void CPCDlssPrep::configurePushConstant(vkh::PipelineLayoutManager &manager) {
        vkh::HostDataObjectManager host;
        host.reserve<glm::uvec4>(PUSH_SLOT);
        slotPush = std::make_unique<vkh::PushConstant>(VK_SHADER_STAGE_COMPUTE_BIT, std::move(host));
        manager.appendPushConstantManager(slotPush.get());
    }

    void CPCDlssPrep::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::Sampler &linear = pickFromGlobalRepository<vkh::GlobalSamplerRepo, vkh::Sampler &>(samplerInfo(VK_FILTER_LINEAR));
        vkh::Sampler &nearest = pickFromGlobalRepository<vkh::GlobalSamplerRepo, vkh::Sampler &>(samplerInfo(VK_FILTER_NEAREST));
        auto &shared = wc.getSharedImageContext();
        vkh::DescriptorManager manager;
        const std::pair<uint32_t, vkh::Sampler *> inputs[] = {{SharedImageIndices::MF_SCENE_COLOR, &nearest},
                                                              {SharedImageIndices::MF_VOLUMETRIC, &linear},
                                                              {SharedImageIndices::MF_CLOUDS, &linear},
                                                              {SharedImageIndices::MF_SCENE_DEPTH, &nearest}};
        uint32_t binding = 0;
        for (const auto &[index, sampler]: inputs) {
            auto s = std::make_unique<vkh::CombinedImageSampler>(wc.core, *sampler, true);
            s->setImageContextMF(shared.getImageContextMF(index));
            manager.appendCombinedImgSampler(binding++, VK_SHADER_STAGE_COMPUTE_BIT, std::move(s));
        }
        manager.appendExternSSBO(4, VK_SHADER_STAGE_COMPUTE_BIT,
                                 std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        for (const uint32_t index: {SharedImageIndices::MF_DLSS_COLOR, SharedImageIndices::MF_DLSS_MOTION}) {
            auto image = std::make_unique<vkh::StorageImage>(wc.core, true);
            image->setImageContextMF(shared.getImageContextMF(index));
            manager.appendStorageImage(index == SharedImageIndices::MF_DLSS_COLOR ? 5 : 6, VK_SHADER_STAGE_COMPUTE_BIT,
                                       std::move(image));
        }
        auto flow = std::make_unique<vkh::CombinedImageSampler>(wc.core, nearest, true);
        flow->setImageContextMF(shared.getImageContextMF(SharedImageIndices::MF_FLOW));
        manager.appendCombinedImgSampler(7, VK_SHADER_STAGE_COMPUTE_BIT, std::move(flow));
        appendUniqueDescriptor(SET_INPUTS, descriptors, std::move(manager));
    }

    void CPCDlssPrep::writeAll() {
        vkh::Descriptor &descriptor = getDescriptor(SET_INPUTS);
        auto &shared = wc.getSharedImageContext();
        const uint32_t inputs[] = {SharedImageIndices::MF_SCENE_COLOR, SharedImageIndices::MF_VOLUMETRIC,
                                   SharedImageIndices::MF_CLOUDS, SharedImageIndices::MF_SCENE_DEPTH};
        for (uint32_t b = 0; b < 4; ++b) descriptor.get<vkh::CombinedImageSampler>(0, b).setImageContextMF(shared.getImageContextMF(inputs[b]));
        descriptor.get<vkh::CombinedImageSampler>(0, 7).setImageContextMF(shared.getImageContextMF(SharedImageIndices::MF_FLOW));
        if (frames != nullptr) descriptor.get<vkh::ExternShaderStorage>(0, 4).context = *frames;
        descriptor.get<vkh::StorageImage>(0, 5).setImageContextMF(shared.getImageContextMF(SharedImageIndices::MF_DLSS_COLOR));
        descriptor.get<vkh::StorageImage>(0, 6).setImageContextMF(shared.getImageContextMF(SharedImageIndices::MF_DLSS_MOTION));
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }
} // namespace merutilm::biome
