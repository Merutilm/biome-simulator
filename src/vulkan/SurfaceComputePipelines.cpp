//
// Created by Claude Opus 5.6 on 2026-12-26.
//

#include "SurfaceComputePipelines.hpp"

#include <algorithm>
#include <cstdint>
#include <glm/gtc/packing.hpp>
#include <vulkan-helper/engine/img/StorageImage.hpp>
#include "render/NearWater.hpp"
#include "render/SurfaceCache.hpp"
#include "render/VolcanicSmoke.hpp"

namespace merutilm::biome {

    namespace {
        std::unique_ptr<vkh::StorageImage> storageImage(vkh::Core &core, const vkh::ImageContext &image) {
            auto result = std::make_unique<vkh::StorageImage>(core, false);
            result->setImageContext(image);
            return result;
        }
    } // namespace

    // ---------------- surface cache ----------------

    void CPCSurfaceFill::configurePushConstant(vkh::PipelineLayoutManager &manager) {
        vkh::HostDataObjectManager host;
        host.reserve<SurfaceFillPush>(PUSH_RECTANGLE);
        push = std::make_unique<vkh::PushConstant>(VK_SHADER_STAGE_COMPUTE_BIT, std::move(host));
        manager.appendPushConstantManager(push.get());
    }

    void CPCSurfaceFill::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        const SurfaceCache &cache = SurfaceCache::get();
        vkh::DescriptorManager manager;
        manager.appendStorageImage(0, VK_SHADER_STAGE_COMPUTE_BIT, storageImage(wc.core, cache.getHeights()));
        manager.appendStorageImage(1, VK_SHADER_STAGE_COMPUTE_BIT, storageImage(wc.core, cache.getClimate()));
        manager.appendExternSSBO(2, VK_SHADER_STAGE_COMPUTE_BIT, std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        appendUniqueDescriptor(SET_OUTPUTS, descriptors, std::move(manager));
    }

    void CPCSurfaceFill::bindImages(const vkh::BufferContext &waterNet) {
        vkh::Descriptor &descriptor = getDescriptor(SET_OUTPUTS);
        descriptor.get<vkh::ExternShaderStorage>(0, 2).context = waterNet;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void CPCSurfaceFill::setRectangle(const SurfaceFillPush &rectangle) {
        push->getHostObject().set<SurfaceFillPush>(PUSH_RECTANGLE, rectangle);
        setGroupCount({static_cast<uint32_t>(rectangle.size.x + 7) / 8, static_cast<uint32_t>(rectangle.size.y + 7) / 8, 1});
    }

    // ---------------- flood of the rivers ----------------

    void CPCFlood::configurePushConstant(vkh::PipelineLayoutManager &manager) {
        vkh::HostDataObjectManager host;
        host.reserve<FloodPush>(PUSH_RECTANGLE);
        push = std::make_unique<vkh::PushConstant>(VK_SHADER_STAGE_COMPUTE_BIT, std::move(host));
        manager.appendPushConstantManager(push.get());
    }

    void CPCFlood::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        const SurfaceCache &cache = SurfaceCache::get();
        vkh::DescriptorManager manager;
        manager.appendStorageImage(0, VK_SHADER_STAGE_COMPUTE_BIT, storageImage(wc.core, cache.getHeights()));
        manager.appendStorageImage(1, VK_SHADER_STAGE_COMPUTE_BIT, storageImage(wc.core, cache.getClimate()));
        appendUniqueDescriptor(SET_IMAGES, descriptors, std::move(manager));
    }

    void CPCFlood::bindImages() {
        vkh::Descriptor &descriptor = getDescriptor(SET_IMAGES);
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void CPCFlood::setRectangle(const SurfaceFillPush &rectangle, const calc::FloodField &field) {
        FloodPush flood = {.first = rectangle.first, .size = rectangle.size, .origin = field.first, .level = rectangle.level, .unused = 0, .corners = {}};
        std::ranges::transform(field.corners, flood.corners.begin(), [](const glm::vec2 &corner) { return glm::packUnorm2x16(corner); });
        push->getHostObject().set<FloodPush>(PUSH_RECTANGLE, flood);
        setGroupCount({static_cast<uint32_t>(rectangle.size.x + 7) / 8, static_cast<uint32_t>(rectangle.size.y + 7) / 8, 1});
    }

    // ---------------- cloud shadow ----------------

    void CPCCloudShadow::configurePushConstant(vkh::PipelineLayoutManager &manager) {
        vkh::HostDataObjectManager host;
        host.reserve<ScenePush>(PUSH_SCENE);
        scenePush = std::make_unique<vkh::PushConstant>(VK_SHADER_STAGE_COMPUTE_BIT, std::move(host));
        manager.appendPushConstantManager(scenePush.get());
    }

    void CPCCloudShadow::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        const SurfaceCache &cache = SurfaceCache::get();
        vkh::DescriptorManager manager;
        cache.appendInputs(manager, 0, VK_SHADER_STAGE_COMPUTE_BIT, true);
        manager.appendStorageImage(3, VK_SHADER_STAGE_COMPUTE_BIT, storageImage(wc.core, cache.getCloudShadow()));
        manager.appendExternSSBO(4, VK_SHADER_STAGE_COMPUTE_BIT, std::make_unique<vkh::ExternShaderStorage>(VolcanicSmoke::get().getBuffer()));
        appendUniqueDescriptor(SET_INPUTS, descriptors, std::move(manager));
    }

    void CPCCloudShadow::bindImages() {
        vkh::Descriptor &descriptor = getDescriptor(SET_INPUTS);
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void CPCCloudShadow::setRows(ScenePush scene, const int32_t first, const int32_t count) {
        scene.viewProj[0].x = static_cast<float>(first); // the matrix is not used by the pass
        scenePush->getHostObject().set<ScenePush>(PUSH_SCENE, scene);
        setGroupCount({SurfaceCache::SIZE / 8, static_cast<uint32_t>(count) / 8, SurfaceCache::SHADOW_LAYERS});
    }

    // ---------------- traces of the water ----------------

    void CPCNearWater::configurePushConstant(vkh::PipelineLayoutManager &manager) {
        vkh::HostDataObjectManager host;
        host.reserve<ScenePush>(PUSH_SCENE);
        scenePush = std::make_unique<vkh::PushConstant>(VK_SHADER_STAGE_COMPUTE_BIT, std::move(host));
        manager.appendPushConstantManager(scenePush.get());
    }

    void CPCNearWater::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        const NearWater &water = NearWater::get();
        vkh::DescriptorManager manager;
        SurfaceCache::get().appendInputs(manager, 0, VK_SHADER_STAGE_COMPUTE_BIT);
        manager.appendStorageImage(3, VK_SHADER_STAGE_COMPUTE_BIT, storageImage(wc.core, water.getImage()));
        manager.appendExternSSBO(4, VK_SHADER_STAGE_COMPUTE_BIT, std::make_unique<vkh::ExternShaderStorage>(water.getSources()));
        appendUniqueDescriptor(SET_INPUTS, descriptors, std::move(manager));
    }

    void CPCNearWater::bindImages() {
        vkh::Descriptor &descriptor = getDescriptor(SET_INPUTS);
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void CPCNearWater::setPart(ScenePush scene, const Part &part) {
        // the matrix is not used by the pass
        scene.viewProj[0] = {part.sand ? 1.0f : 0.0f, static_cast<float>(part.layer), part.dt, part.sea};
        scene.viewProj[1] = {static_cast<float>(part.firstRow), static_cast<float>(part.firstSource), static_cast<float>(part.touches),
                             static_cast<float>(part.stones)};
        scene.viewProj[2] = {part.forget ? 1.0f : 0.0f, part.waves, part.trace.y, part.trace.z};
        scenePush->getHostObject().set<ScenePush>(PUSH_SCENE, scene);
        setGroupCount({NearWater::SIZE / 8, part.rows / 8, 1});
    }

    // ---------------- world map ----------------

    void CPCWorldMap::configurePushConstant(vkh::PipelineLayoutManager &manager) {
        vkh::HostDataObjectManager host;
        host.reserve<WorldMapPush>(PUSH_AREA);
        push = std::make_unique<vkh::PushConstant>(VK_SHADER_STAGE_COMPUTE_BIT, std::move(host));
        manager.appendPushConstantManager(push.get());
    }

    void CPCWorldMap::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::DescriptorManager manager;
        manager.appendStorageImage(0, VK_SHADER_STAGE_COMPUTE_BIT, std::make_unique<vkh::StorageImage>(wc.core, false));
        manager.appendExternSSBO(1, VK_SHADER_STAGE_COMPUTE_BIT, std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        appendUniqueDescriptor(SET_OUTPUT, descriptors, std::move(manager));
    }

    void CPCWorldMap::bindImage(const vkh::ImageContext &picture, const vkh::BufferContext &waterNet) {
        vkh::Descriptor &descriptor = getDescriptor(SET_OUTPUT);
        descriptor.get<vkh::StorageImage>(0, 0).setImageContext(picture);
        descriptor.get<vkh::ExternShaderStorage>(0, 1).context = waterNet;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void CPCWorldMap::setTile(const WorldMapPush &tile) {
        push->getHostObject().set<WorldMapPush>(PUSH_AREA, tile);
        setGroupCount({MapLayer::TILE / 8, MapLayer::TILE / 8, 1});
    }

    // ---------------- clouds over the map ----------------

    void CPCMapClouds::configurePushConstant(vkh::PipelineLayoutManager &manager) {
        vkh::HostDataObjectManager host;
        host.reserve<MapCloudsPush>(PUSH_SKY);
        push = std::make_unique<vkh::PushConstant>(VK_SHADER_STAGE_COMPUTE_BIT, std::move(host));
        manager.appendPushConstantManager(push.get());
    }

    void CPCMapClouds::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::DescriptorManager manager;
        manager.appendStorageImage(0, VK_SHADER_STAGE_COMPUTE_BIT, std::make_unique<vkh::StorageImage>(wc.core, false));
        manager.appendExternSSBO(1, VK_SHADER_STAGE_COMPUTE_BIT, std::make_unique<vkh::ExternShaderStorage>(engine.getSharedResource().dummyBuffer));
        appendUniqueDescriptor(SET_OUTPUT, descriptors, std::move(manager));
    }

    void CPCMapClouds::bindImage(const vkh::ImageContext &picture, const vkh::BufferContext &waterNet) {
        vkh::Descriptor &descriptor = getDescriptor(SET_OUTPUT);
        descriptor.get<vkh::StorageImage>(0, 0).setImageContext(picture);
        descriptor.get<vkh::ExternShaderStorage>(0, 1).context = waterNet;
        writeDescriptorMF([&descriptor](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            descriptor.queue(queue, frameIndex, {}, {});
        });
    }

    void CPCMapClouds::setSky(const MapCloudsPush &sky, const glm::ivec2 size) {
        push->getHostObject().set<MapCloudsPush>(PUSH_SKY, sky);
        setGroupCount({static_cast<uint32_t>(size.x) / 8, static_cast<uint32_t>(size.y) / 8, 1});
    }
} // namespace merutilm::biome
