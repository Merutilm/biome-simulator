//
// Created by Claude Opus 5.5 on 2026-12-22.
//

#include "TerrainComputePipelines.hpp"

namespace merutilm::biome {

    void CPCTerrainBase::configurePushConstant(vkh::PipelineLayoutManager &pipelineLayoutManager) {
        vkh::HostDataObjectManager manager;
        manager.reserve<ChunkPassParams>(PUSH_PARAMS);
        paramsPush = std::make_unique<vkh::PushConstant>(VK_SHADER_STAGE_COMPUTE_BIT, std::move(manager));
        pipelineLayoutManager.appendPushConstantManager(paramsPush.get());
    }

    void CPCTerrainBase::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::DescriptorManager manager;
        for (uint32_t i = 0; i < bindingCount; ++i) {
            manager.appendExternSSBO(i, VK_SHADER_STAGE_COMPUTE_BIT,
                                     std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        }
        appendUniqueDescriptor(SET_BUFFERS, descriptors, std::move(manager));
    }

    void CPCTerrainBase::bindBuffers(const std::vector<const vkh::BufferContext *> &buffers) {
        if (buffers.size() != bindingCount) {
            throw vkh::exception_invalid_args("terrain compute pass: binding count mismatch");
        }
        vkh::Descriptor &descriptor = getDescriptor(SET_BUFFERS);
        for (uint32_t i = 0; i < bindingCount; ++i) {
            descriptor.get<vkh::ExternShaderStorage>(0, i).context = *buffers[i];
        }
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }
} // namespace merutilm::biome
