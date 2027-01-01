//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <vulkan-helper/engine/configurator/ComputePipelineConfigurator.hpp>
#include <vulkan-helper/engine/accel/ExternAccelerationStructure.hpp>
#include "../render/SurfaceCache.hpp"
#include "../terrain/TerrainLayout.hpp"

namespace merutilm::biome {

    /** grass_generate.comp push constants. */
    struct GrassGenerateParams {
        glm::ivec4 chunk;       // xyz: LOD-0 chunk coordinate, w: chunk table slot
        glm::ivec4 cameraChunk; // xyz: camera LOD-0 chunk (TLAS space origin), w: world seed
        glm::uvec4 slot;        // x: grass slot, y: triangles, z: tufts per slot, w: unused
    };
    static_assert(sizeof(GrassGenerateParams) == 48);

    /** What of the moment the grass answers to. */
    struct GrassMoment {
        // s, of the scene
        float time = 0;

        // 0 .. 1, WeatherCycle::getLevel
        float storm = 0;

        // 1 where grass has been trodden down (TroddenMap), and 2 more while rivers are in flood or the land is still wet of it
        float trodden = 0;

        // 0 .. 1, dew and frost of the night (calc::rime_fall)
        float rime = 0;
    };

    /** grass_cull.comp push constants. */
    struct GrassCullParams {
        glm::mat4 viewProj;     // camera-relative
        glm::ivec4 cameraChunk; // xyz: camera LOD-0 chunk, w: frame index
        glm::vec4 cameraFrac;   // xyz: camera position inside its chunk, w: grass radius
        glm::uvec4 counts;      // x: slots, y: tufts per slot, z: max visible per frame, w: 1 = finalize pass
        GrassMoment moment;
    };
    static_assert(sizeof(GrassCullParams) == 128);

    /**
     * Compute pass with one unique descriptor set of extern SSBOs (+ optionally a per-frame TLAS at the last binding)
     * and a push constant of type P.
     */
    template<typename P>
    class CPCGrassBase : public vkh::ComputePipelineConfigurator {
        std::unique_ptr<vkh::PushConstant> paramsPush = nullptr;
        uint32_t ssboCount;
        bool withTlas;

        // the textures of SurfaceCache at the last bindings
        bool withSurface;

    public:
        static constexpr uint32_t SET_BUFFERS = 0;
        static constexpr uint32_t PUSH_PARAMS = 0;

        CPCGrassBase(vkh::Engine &engine, vkh::WindowContext &wc, const std::string &compName, const uint32_t ssboCount,
                     const bool withTlas, const bool withSurface = false) :
            ComputePipelineConfigurator(engine, wc, compName), ssboCount(ssboCount), withTlas(withTlas), withSurface(withSurface) {}

        void updateQueue(vkh::DescriptorUpdateQueue &, uint32_t) override {}

        void pipelineInitialized() override {}

        void renderContextRefreshed() override {}

        void setParams(const P &params) const { paramsPush->getHostObject().template set<P>(PUSH_PARAMS, params); }

        void bindBuffers(const std::vector<const vkh::BufferContext *> &buffers,
                         const std::vector<VkAccelerationStructureKHR> &tlas = {}) {
            vkh::Descriptor &descriptor = getDescriptor(SET_BUFFERS);
            for (uint32_t i = 0; i < ssboCount; ++i) descriptor.get<vkh::ExternShaderStorage>(0, i).context = *buffers[i];
            if (withTlas) descriptor.get<vkh::ExternAccelerationStructure>(0, ssboCount).handles = tlas;
            writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
                descriptor.queue(queue, frameIndex, {}, {});
            });
        }

    protected:
        void configurePushConstant(vkh::PipelineLayoutManager &pipelineLayoutManager) override {
            vkh::HostDataObjectManager manager;
            manager.reserve<P>(PUSH_PARAMS);
            paramsPush = std::make_unique<vkh::PushConstant>(VK_SHADER_STAGE_COMPUTE_BIT, std::move(manager));
            pipelineLayoutManager.appendPushConstantManager(paramsPush.get());
        }

        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override {
            vkh::DescriptorManager manager;
            for (uint32_t i = 0; i < ssboCount; ++i) {
                manager.appendExternSSBO(i, VK_SHADER_STAGE_COMPUTE_BIT,
                                         std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
            }
            if (withTlas) {
                manager.appendAccelerationStructure(ssboCount, VK_SHADER_STAGE_COMPUTE_BIT,
                                                    std::make_unique<vkh::ExternAccelerationStructure>());
            }
            if (withSurface) SurfaceCache::get().appendInputs(manager, ssboCount, VK_SHADER_STAGE_COMPUTE_BIT);
            appendUniqueDescriptor(SET_BUFFERS, descriptors, std::move(manager));
        }
    };

    /** 0 terrain vertices, 1 terrain uint16 indices, 2 chunk table, 3 tufts (write), 4 slot counters (atomic), 5 DrainageBuffer,
     *  6 TLAS */
    struct CPCGrassGenerate final : CPCGrassBase<GrassGenerateParams> {
        CPCGrassGenerate(vkh::Engine &engine, vkh::WindowContext &wc) :
            CPCGrassBase(engine, wc, "grass_generate.comp", 6, true) {}
    };

    /** 0 tufts, 1 slot chunks, 2 slot active (per frame), 3 slot counters, 4 visible list (write), 5 draw commands, 6 TroddenMap,
     *  7 shadows of the mammals, 8 - 10 SurfaceCache */
    struct CPCGrassCull final : CPCGrassBase<GrassCullParams> {
        CPCGrassCull(vkh::Engine &engine, vkh::WindowContext &wc) : CPCGrassBase(engine, wc, "grass_cull.comp", 8, false, true) {}
    };
} // namespace merutilm::biome
