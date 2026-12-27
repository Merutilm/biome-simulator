//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-27.
//

#pragma once
#include <vulkan-helper/engine/configurator/ComputePipelineConfigurator.hpp>
#include "SharedImageIndices.hpp"
#include "ScenePipelines.hpp"

namespace merutilm::biome {

    /** exposure.comp push constants. */
    struct ExposureParams {
        float dt;
        float autoEnabled;
        float compensation; // EV
        float reset;

        // least luminance the eye adapts to
        float floor;
    };

    /**
     * Eye adaptation: one 16x16 workgroup reads the 1/32 bloom level (linear sampler, per frame) and updates the
     * exposure state SSBO (adapted luminance, exposure) read by present.frag.
     */
    class CPCExposure final : public vkh::ComputePipelineConfigurator {
        std::unique_ptr<vkh::PushConstant> paramsPush = nullptr;
        const vkh::BufferContext *state = nullptr;

    public:
        static constexpr uint32_t SET_INPUTS = 0;
        static constexpr uint32_t PUSH_PARAMS = 0;
        static constexpr uint32_t SOURCE = SharedImageIndices::MF_BLOOM_DOWN_1 + SharedImageIndices::BLOOM_LEVELS - 1;

        CPCExposure(vkh::Engine &engine, vkh::WindowContext &wc) : ComputePipelineConfigurator(engine, wc, "exposure.comp") {}

        void updateQueue(vkh::DescriptorUpdateQueue &, uint32_t) override {}

        void pipelineInitialized() override {}

        void renderContextRefreshed() override { writeAll(); }

        void setParams(const ExposureParams &params) const {
            paramsPush->getHostObject().set<ExposureParams>(PUSH_PARAMS, params);
        }

        void bindState(const vkh::BufferContext &buffer) {
            state = &buffer;
            writeAll();
        }

        /** Re-points the sampler at the (recreated) shared image and rewrites both frames. */
        void writeAll();

    protected:
        void configurePushConstant(vkh::PipelineLayoutManager &manager) override;

        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;
    };

    /** gi_update.comp: one thread per updated probe (64 per group). Bindings: 0 probes, 1 TLAS, 2-4 terrain pools. */
    class CPCGiUpdate final : public vkh::ComputePipelineConfigurator {
        std::unique_ptr<vkh::PushConstant> scenePush = nullptr;
        bool bound = false;

    public:
        static constexpr uint32_t SET_INPUTS = 0;
        static constexpr uint32_t PUSH_SCENE = 0;

        CPCGiUpdate(vkh::Engine &engine, vkh::WindowContext &wc) : ComputePipelineConfigurator(engine, wc, "gi_update.comp") {}

        void updateQueue(vkh::DescriptorUpdateQueue &, uint32_t) override {}

        void pipelineInitialized() override {}

        void renderContextRefreshed() override {}

        void setScene(const ScenePush &push) const { scenePush->getHostObject().set<ScenePush>(PUSH_SCENE, push); }

        void bindBuffers(const vkh::BufferContext &vertexPool, const vkh::BufferContext &indexPool,
                         const vkh::BufferContext &chunkTable, const std::vector<VkAccelerationStructureKHR> &tlas);

        [[nodiscard]] bool isBound() const { return bound; }

    protected:
        void configurePushConstant(vkh::PipelineLayoutManager &manager) override;

        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;
    };

    /**
     * dlss_prep.comp (8x8 groups at the internal resolution): DLSS colour (composited) and motion vectors.
     * Bindings: 0 scene colour, 1 light shafts, 2 clouds, 3 depth, 4 frame data, 5 colour out, 6 motion out.
     * Created only when DLSS is active (the two output images exist only then).
     */
    class CPCDlssPrep final : public vkh::ComputePipelineConfigurator {
        std::unique_ptr<vkh::PushConstant> slotPush = nullptr;
        const vkh::BufferContext *frames = nullptr;

    public:
        static constexpr uint32_t SET_INPUTS = 0;
        static constexpr uint32_t PUSH_SLOT = 0;

        CPCDlssPrep(vkh::Engine &engine, vkh::WindowContext &wc) : ComputePipelineConfigurator(engine, wc, "dlss_prep.comp") {}

        void updateQueue(vkh::DescriptorUpdateQueue &, uint32_t) override {}

        void pipelineInitialized() override {}

        void renderContextRefreshed() override { writeAll(); }

        void setSlot(const uint32_t slot) const { slotPush->getHostObject().set<glm::uvec4>(PUSH_SLOT, glm::uvec4(slot, 0, 0, 0)); }

        void bindFrames(const vkh::BufferContext &buffer) {
            frames = &buffer;
            writeAll();
        }

        /** Re-points every image at the (recreated) shared images and rewrites both frames. */
        void writeAll();

    protected:
        void configurePushConstant(vkh::PipelineLayoutManager &manager) override;

        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;
    };
} // namespace merutilm::biome
