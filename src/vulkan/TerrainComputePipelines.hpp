//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <vulkan-helper/engine/configurator/ComputePipelineConfigurator.hpp>
#include "../terrain/TerrainLayout.hpp"

namespace merutilm::biome {

    /**
     * Base for the chunk compute passes: one unique descriptor set of extern SSBOs (owned by ChunkGenerator)
     * and a ChunkPassParams push constant. The SSBOs start as the engine's dummy buffer and are bound by bindBuffers.
     */
    class CPCTerrainBase : public vkh::ComputePipelineConfigurator {
        std::unique_ptr<vkh::PushConstant> paramsPush = nullptr;
        uint32_t bindingCount;

    public:
        static constexpr uint32_t SET_BUFFERS = 0;
        static constexpr uint32_t PUSH_PARAMS = 0;

        explicit CPCTerrainBase(vkh::Engine &engine, vkh::WindowContext &wc, const std::string &compName,
                                const uint32_t bindingCount) :
            ComputePipelineConfigurator(engine, wc, compName), bindingCount(bindingCount) {}

        void updateQueue(vkh::DescriptorUpdateQueue &, uint32_t) override {}

        void pipelineInitialized() override {}

        void renderContextRefreshed() override {}

        void setParams(const ChunkPassParams &params) const {
            paramsPush->getHostObject().set<ChunkPassParams>(PUSH_PARAMS, params);
        }

        void bindBuffers(const std::vector<const vkh::BufferContext *> &buffers);

    protected:
        void configurePushConstant(vkh::PipelineLayoutManager &pipelineLayoutManager) override;

        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;
    };

    /** binding 0: batch density scratch (write), 1: DrainageBuffer */
    struct CPCChunkDensity final : CPCTerrainBase {
        explicit CPCChunkDensity(vkh::Engine &engine, vkh::WindowContext &wc) :
            CPCTerrainBase(engine, wc, "chunk_density.comp", 2) {}
    };

    /** binding 0: scratch (read), 1: vertex pool (write), 2: per-slot counters (atomic), 3: uint16 index pool (write),
     *  4: per-slot edge -> vertex table, 5: TransvoxelTables */
    struct CPCChunkExtract final : CPCTerrainBase {
        explicit CPCChunkExtract(vkh::Engine &engine, vkh::WindowContext &wc) :
            CPCTerrainBase(engine, wc, "chunk_extract.comp", 6) {}
    };
} // namespace merutilm::biome
