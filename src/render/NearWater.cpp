//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "NearWater.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <vulkan-helper/engine/img/CombinedImageSampler.hpp>
#include <vulkan-helper/engine/repo/GlobalSamplerRepo.hpp>
#include <vulkan-helper/util/Constants.hpp>
#include "SurfaceCache.hpp"
#include "terrain/Density.hpp"
#include "vulkan/SurfaceComputePipelines.hpp"

namespace merutilm::biome {

    NearWater *NearWater::current = nullptr;

    NearWater::NearWater(vkh::Engine &engine) : engine(engine) {
        vkh::Core &core = engine.getCore();
        image = vkh::ImageContext::createContext(core, {.imageType = VK_IMAGE_TYPE_2D,
                                                        .imageViewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY,
                                                        .imageFormat = VK_FORMAT_R16G16B16A16_SFLOAT,
                                                        .extent = {SIZE, SIZE, 1},
                                                        .useMipmap = false,
                                                        .arrayLayers = LAYERS,
                                                        .samples = VK_SAMPLE_COUNT_1_BIT,
                                                        .imageTiling = VK_IMAGE_TILING_OPTIMAL,
                                                        .usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                                        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                                        .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});
        constexpr VkDeviceSize BYTES = sizeof(glm::vec4) * SOURCES * vkh::Constants::MAX_FRAMES_IN_FLIGHT;
        sources = vkh::BufferContext::createContext(core, {.size = BYTES,
                                                           .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                                           .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT});
        vkh::BufferContext::mapMemory(core, sources);
        std::memset(sources.mappedMemory, 0, BYTES);
        current = this;
    }

    NearWater::~NearWater() {
        vkh::ImageContext::destroyContext(engine.getCore(), image);
        vkh::BufferContext::destroyContext(engine.getCore(), sources);
        if (current == this) current = nullptr;
    }

    NearWater &NearWater::get() {
        if (current == nullptr) throw std::runtime_error("NearWater not created");
        return *current;
    }

    void NearWater::appendInput(vkh::DescriptorManager &manager, const uint32_t binding, const VkShaderStageFlags stages) const {
        vkh::Sampler &sampler = engine.getGlobalRepositories().getRepository<vkh::GlobalSamplerRepo>()->pick(
                VkSamplerCreateInfo{.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                                    .magFilter = VK_FILTER_LINEAR,
                                    .minFilter = VK_FILTER_LINEAR,
                                    .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
                                    .addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT,
                                    .addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT,
                                    .addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT,
                                    .maxAnisotropy = 1,
                                    .compareOp = VK_COMPARE_OP_ALWAYS});
        auto input = std::make_unique<vkh::CombinedImageSampler>(engine.getCore(), sampler, false);
        input->setImageContext(image);
        manager.appendCombinedImgSampler(binding, stages, std::move(input));
    }

    void NearWater::touch(const glm::dvec2 at, const float radius, const float strength) {
        if (touches.size() < MAX_TOUCHES) touches.push_back({.at = at, .radius = radius, .strength = strength});
    }

    void NearWater::push(const glm::dvec2 at, const float radius, const float strength) {
        if (pushes.size() < MAX_TOUCHES) pushes.push_back({.at = at, .radius = radius, .strength = strength});
    }

    bool NearWater::besideSea(const uint32_t seed, const glm::dvec2 camera) {
        // m, up to MOVED the answers of the last round still hold
        constexpr double JUMPED = 32.0, MOVED = 2.0;

        // the noise of the ground moves the shore away from the line of the base height
        constexpr float REACHED = 9.0f, FARTHEST = 58.0f;
        const auto ask = [&](const uint32_t index) {
            const float way = FARTHEST * std::sqrt((static_cast<float>(index) + 0.5f) / PROBES), angle = 2.39996f * static_cast<float>(index);
            float mountain;
            const float height = calc::base_height(glm::vec2(camera) + way * glm::vec2(std::cos(angle), std::sin(angle)), seed, &mountain);
            beach[index] = std::abs(height - static_cast<float>(Constants::SEA_LEVEL)) < REACHED;
        };
        if (glm::distance(camera, probedAt) > JUMPED || seed != probedSeed) {
            for (uint32_t i = 0; i < PROBES; ++i) ask(i);
            probedAt = camera;
            probedSeed = seed;
        } else if (probe != 0 || glm::distance(camera, probedAt) > MOVED) {
            if (probe == 0) probedAt = camera;
            ask(probe);
            probe = (probe + 1) % PROBES;
        }
        return std::ranges::find(beach, true) != beach.end();
    }

    uint32_t NearWater::writeTouches(const uint32_t frameIndex, const ScenePush &scene, const float dt) {
        // rad/s and s: three or four rings 35 cm apart
        constexpr float SWING = 15.0f, FADES = 0.22f, OVER = 0.9f;
        const glm::dvec2 chunk = glm::dvec2(scene.cameraChunk.x, scene.cameraChunk.z) * static_cast<double>(Constants::CHUNK_SIZE0);
        auto *target = static_cast<glm::vec4 *>(static_cast<void *>(sources.mappedMemory)) + static_cast<size_t>(frameIndex) * SOURCES;
        uint32_t count = 0;
        const auto write = [&](const Touch &touch, const float strength) {
            if (count < MAX_TOUCHES) target[count++] = {glm::vec2(touch.at - chunk), touch.radius, strength};
        };
        for (const Touch &push: pushes) write(push, push.strength);
        for (Touch &touch: touches) {
            write(touch, touch.strength * std::cos(SWING * touch.age) * std::exp(-touch.age / FADES) * SWING * dt);
            touch.age += dt;
        }
        pushes.clear();
        std::erase_if(touches, [](const Touch &touch) { return touch.age > OVER; });
        return count;
    }

    uint32_t NearWater::writeStones(const uint32_t frameIndex, const ScenePush &scene, const glm::dvec2 camera, const double eye, const float flood, const uint32_t seed) {
        // m, and how far below the surface a stone still moves it
        constexpr double FARTHEST = 16.5;
        constexpr float FELT = -0.22f;
        stoneCells.settle(camera, [seed](const glm::ivec2 cell) {
            StoneCell result = {.cell = cell, .stones = placeWaterStones(seed, cell), .rises = {}};
            for (const WaterStone &stone: result.stones) {
                result.rises.push_back(stone.sea ? 0.0f : calc::flood_ground(calc::terrain_column(glm::vec2(stone.at), seed), seed).rise);
            }
            return result;
        });

        // a flood covers them
        std::vector<WaterStone> near;
        for (const StoneCell &cell: stoneCells.getGroups()) {
            for (size_t i = 0; i < cell.stones.size(); ++i) {
                WaterStone stone = cell.stones[i];
                stone.above -= cell.rises[i] * flood;
                stone.level += cell.rises[i] * flood;
                stone.flow *= 1.0f + 0.6f * std::min(cell.rises[i], 1.0f) * flood;
                if (stone.above > FELT && std::abs(stone.level - eye) < FARTHEST && glm::distance(stone.at, camera) < FARTHEST) near.push_back(stone);
            }
        }
        std::ranges::sort(near, {}, [camera](const WaterStone &stone) { return glm::distance(stone.at, camera) - 2.0 * stone.radius; });
        const auto count = static_cast<uint32_t>(std::min<size_t>(near.size(), MAX_STONES));
        const glm::dvec2 chunk = glm::dvec2(scene.cameraChunk.x, scene.cameraChunk.z) * static_cast<double>(Constants::CHUNK_SIZE0);
        auto *target = static_cast<glm::vec4 *>(static_cast<void *>(sources.mappedMemory)) + static_cast<size_t>(frameIndex) * SOURCES + MAX_TOUCHES;
        for (uint32_t i = 0; i < count; ++i) {
            const WaterStone &stone = near[i];
            target[2 * i] = {glm::vec2(stone.at - chunk), stone.radius, stone.sea ? 1.0f : 0.0f};
            target[2 * i + 1] = {stone.flow, 6.0f * stone.plant.yaw, 1.0f - glm::smoothstep(0.0f, -FELT, -stone.above)};
        }
        return count;
    }

    void NearWater::cmdUpdate(const VkCommandBuffer cbh, const uint32_t frameIndex, const ScenePush &scene, const float sea, const Breakers &breakers,
                              const calc::FloodField &field, CPCNearWater &pass) {
        // s until the rings have run out
        constexpr float CALMS = 9.0f;

        // m: SAND_REACH and what lies above the sea of it
        constexpr double SAND_SEEN = 66.0;
        const float time = scene.cameraFrac.w, dt = std::clamp(time - lastTime, 0.0f, 0.1f);
        lastTime = time;
        const glm::dvec2 camera = glm::dvec2(scene.cameraChunk.x, scene.cameraChunk.z) * static_cast<double>(Constants::CHUNK_SIZE0) +
                                  glm::dvec2(scene.cameraFrac.x, scene.cameraFrac.z);
        const double eye = scene.cameraChunk.y * static_cast<double>(Constants::CHUNK_SIZE0) + scene.cameraFrac.y;
        const uint32_t seed = seedOf(scene);
        if (seed != probedSeed) stoneCells.clear();
        const uint32_t stones = writeStones(frameIndex, scene, camera, eye, field.at(glm::vec2(camera)).x, seed);
        const uint32_t moved = writeTouches(frameIndex, scene, std::min(dt, 0.04f));
        calmFor = moved > 0 ? 0.0f : calmFor + dt;
        const bool wasRippling = rippling, wasSandy = sandy;
        rippling = calmFor < CALMS || stones > 0;

        // the beach is asked for in any case, so that it is known when the eye comes down
        const bool beside = besideSea(seed, camera);
        sandy = beside && std::abs(eye - Constants::SEA_LEVEL) < SAND_SEEN;
        const bool ripples = rippling || wasRippling || !initialized, sand = sandy || wasSandy || !initialized;
        if (!ripples && !sand) return;
        SurfaceCache::cmdTransition(cbh, image, LAYERS, true, initialized);
        const auto compute = [&](CPCNearWater::Part part) {
            part.firstSource = frameIndex * SOURCES;
            part.sea = sea;
            part.waves = breakers.getClock();
            part.trace = breakers.getTrace();
            pass.setPart(scene, part);
            pass.cmdRender(cbh, frameIndex, {});
        };
        if (ripples) {
            compute({.layer = stateLayer, .dt = dt, .rows = SIZE, .touches = moved, .stones = stones, .forget = !rippling});
            stateLayer = 1 - stateLayer;
        }
        if (sand && !sandy) {
            compute({.sand = true, .rows = SIZE, .forget = true});
        } else if (sand) {
            // the first time the band is new anyway
            const float since = std::clamp(time - bandTimes[band], 0.0f, 1.0f);
            bandTimes[band] = time;
            compute({.sand = true, .dt = since, .firstRow = band * (SIZE / BANDS), .rows = SIZE / BANDS, .forget = false});
            band = (band + 1) % BANDS;
        }
        SurfaceCache::cmdTransition(cbh, image, LAYERS, false, true);
        initialized = true;
    }
} // namespace merutilm::biome
