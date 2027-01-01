//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#include "MammalBuffer.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <glm/gtc/packing.hpp>
#include <stdexcept>
#include <vulkan-helper/engine/executor/ScopedNewCommandBufferExecutor.hpp>
#include <vulkan-helper/engine/executor/ScopedPipelineBarrierRecorder.hpp>
#include <vulkan-helper/util/BufferImageContextUtils.hpp>
#include <vulkan-helper/util/ExecutableUtils.hpp>
#include "terrain/TerrainLayout.hpp"

namespace merutilm::biome {

    namespace {
        constexpr VkMemoryPropertyFlags HOST = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

        /** The numbers in a mapped buffer. */
        template<typename T>
        T *within(const vkh::BufferContext &buffer) { return static_cast<T *>(static_cast<void *>(buffer.mappedMemory)); }
    } // namespace

    MammalBuffer *MammalBuffer::current = nullptr;

    MammalBuffer::MammalBuffer(vkh::Engine &engine, vkh::WindowContext &wc) :
        core(engine.getCore()), meshes(MammalMeshes::load(vkh::ExecutableUtils::getExecutableDirectory() / ".." / "res" / "mammals.bin")) {
        vertices = uploaded(wc.getCommandPool(), std::as_bytes(std::span(meshes.getVertices())), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        indices = uploaded(wc.getCommandPool(), std::as_bytes(std::span(meshes.getIndices())), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        instances = mapped(sizeof(Instance) * CAPACITY * LISTS);
        bones = mapped(sizeof(Rows) * BONES * CAPACITY * LISTS);
        shades = mapped(sizeof(Header) + sizeof(Shade) * SHADED * LISTS);
        current = this;
    }

    MammalBuffer::~MammalBuffer() {
        for (const vkh::BufferContext &buffer: {vertices, indices, instances, bones, shades}) vkh::BufferContext::destroyContext(core, buffer);
        if (current == this) current = nullptr;
    }

    MammalBuffer &MammalBuffer::get() {
        if (current == nullptr) throw std::runtime_error("MammalBuffer not created");
        return *current;
    }

    vkh::BufferContext MammalBuffer::mapped(const VkDeviceSize size) const {
        vkh::BufferContext buffer = vkh::BufferContext::createContext(core, {.size = size, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, .properties = HOST});
        vkh::BufferContext::mapMemory(core, buffer);
        std::memset(buffer.mappedMemory, 0, size);
        return buffer;
    }

    vkh::BufferContext MammalBuffer::uploaded(vkh::CommandPool &commandPool, const std::span<const std::byte> data, const VkBufferUsageFlags usage) const {
        vkh::BufferContext staging = vkh::BufferContext::createContext(core, {.size = data.size(), .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT, .properties = HOST});
        vkh::BufferContext::mapMemory(core, staging);
        std::memcpy(staging.mappedMemory, data.data(), data.size());
        const vkh::BufferContext buffer = vkh::BufferContext::createContext(
                core, {.size = data.size(), .usage = usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT, .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT});
        {
            const vkh::ScopedNewCommandBufferExecutor executor(core, commandPool);
            vkh::BufferImageContextUtils::cmdCopyBuffer(executor.getCommandBuffer(), staging, buffer);
            vkh::ScopedPipelineBarrierRecorder barrier(executor.getCommandBuffer().getCommandBufferHandle());
            barrier.cmdMemoryBarrier(VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_INDEX_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                     VK_PIPELINE_STAGE_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT);
        }

        // the copy has completed
        vkh::BufferContext::destroyContext(core, staging);
        return buffer;
    }

    size_t MammalBuffer::detailFor(const double looks) {
        constexpr std::array<double, MammalMeshes::DETAILS - 1> LEAST = {0.15, 0.045, 0.013};
        return static_cast<size_t>(std::ranges::find_if(LEAST, [&](const double least) { return looks > least; }) - LEAST.begin());
    }

    MammalBuffer::Shade MammalBuffer::shadeOf(const Beast &beast, const MammalRig &rig, const MammalRig::Pose &pose) {
        const auto pieces = rig.outline(pose);
        glm::vec3 low(1e9f), high(-1e9f);
        for (const MammalRig::Capsule &piece: pieces) {
            low = glm::min(low, glm::min(piece.from, piece.to) - piece.radius);
            high = glm::max(high, glm::max(piece.from, piece.to) + piece.radius);
        }
        const glm::vec3 middle = 0.5f * (low + high), forward = {std::sin(beast.yaw), 0.0f, std::cos(beast.yaw)}, left = {forward.z, 0.0f, -forward.x};
        const auto turned = [&](const glm::vec3 &p) { return beast.scale * (left * p.x + glm::vec3(0.0f, p.y, 0.0f) + forward * p.z); };
        const glm::dvec3 at = beast.at + glm::dvec3(turned(middle)), chunk = glm::floor(at / static_cast<double>(Constants::CHUNK_SIZE0));
        Shade shade = {.chunk = glm::ivec4(glm::ivec3(chunk), 0),
                       .ball = {glm::vec3(at - chunk * static_cast<double>(Constants::CHUNK_SIZE0)), 0.5f * beast.scale * glm::length(high - low)},
                       .pieces = {}};
        for (size_t i = 0; i < pieces.size(); ++i) {
            shade.pieces[2 * i] = {turned(pieces[i].from - middle), beast.scale * pieces[i].radius};
            shade.pieces[2 * i + 1] = {turned(pieces[i].to - middle), beast.scale * pieces[i].radius};
        }
        return shade;
    }

    void MammalBuffer::write(const std::vector<Beast> &beasts, const glm::dvec3 &camera, const glm::vec3 &forward, const double time) {
        // m, beyond it the shadow of an animal is not worth a look
        constexpr double SHADE_REACH = 110.0;

        // m, nearer ones shade the ground in view from behind the camera; the others lie outside of this cosine
        constexpr double BESIDE = 40.0, ASIDE = 0.45;
        struct Seen {
            const Beast *beast;
            double away;
            size_t body;
        };
        list = (list + 1) % LISTS;
        std::vector<Seen> seen;
        for (const Beast &beast: beasts) {
            const double away = glm::distance(beast.at, camera), height = planOf(beast.mammal).poll.y * beast.scale;
            const bool visible = away < BESIDE || glm::dot(beast.at - camera, glm::dvec3(forward)) > ASIDE * away;
            if (visible && seen.size() < CAPACITY) seen.push_back({&beast, away, static_cast<size_t>(beast.mammal) * MammalMeshes::DETAILS + detailFor(height / std::max(away, 0.1))});
        }

        // those that shade the ground
        std::ranges::sort(seen, {}, &Seen::away);
        const auto shading = static_cast<size_t>(std::ranges::find_if(seen, [](const Seen &one) { return one.away > SHADE_REACH; }) - seen.begin());
        const double farthest = seen.empty() ? 0.0 : seen[std::min<size_t>(shading, SHADED) - (shading > 0 ? 1 : 0)].away;
        std::ranges::stable_sort(seen, {}, &Seen::body);
        draws.clear();
        balls.clear();
        size_t last = MAMMALS * MammalMeshes::DETAILS;
        uint32_t shaded = 0;
        Instance *out = within<Instance>(instances) + static_cast<size_t>(list) * CAPACITY;
        Rows *rows = within<Rows>(bones) + static_cast<size_t>(list) * CAPACITY * BONES;
        auto *header = within<Header>(shades);
        Shade *shadow = static_cast<Shade *>(static_cast<void *>(header + 1)) + static_cast<size_t>(list) * SHADED;
        for (size_t i = 0; i < seen.size(); ++i) {
            const Beast &beast = *seen[i].beast;
            const MammalRig &rig = MammalRig::of(beast.mammal);
            const MammalRig::State state = beast.stateAt(static_cast<float>(std::fmod(time, 10000.0)));
            const MammalRig::Pose pose = rig.pose(state);

            // from farther away nobody sees an eye
            const auto lids = seen[i].away < 25.0 ? static_cast<int32_t>(255.0f * MammalRig::lidsOf(state)) : 0;
            const glm::dvec3 chunk = glm::floor(beast.at / static_cast<double>(Constants::CHUNK_SIZE0));
            out[i] = {.chunk = {glm::ivec3(chunk), (beast.male ? 1 : 0) + (beast.spotted ? 2 : 0) + (lids << 8)},
                      .place = {glm::vec3(beast.at - chunk * static_cast<double>(Constants::CHUNK_SIZE0)), beast.scale},
                      .velocity = {beast.velocity, beast.pale},
                      .tint = {beast.tint, beast.yaw}};
            for (size_t bone = 0; bone < BONES; ++bone) {
                const glm::mat3 across = glm::transpose(pose[bone].turn);
                for (int32_t k = 0; k < 3; ++k) rows[i * BONES + bone][k] = {across[k], pose[bone].shift[k]};
            }
            if (seen[i].body != last) {
                last = seen[i].body;
                draws.push_back({.body = meshes.rangeOf(beast.mammal, last % MammalMeshes::DETAILS), .first = list * CAPACITY + static_cast<uint32_t>(i), .count = 0});
            }
            ++draws.back().count;
            if (shading > 0 && seen[i].away <= farthest && shaded < SHADED) {
                const Shade shade = shadeOf(beast, rig, pose);
                shadow[shaded++] = shade;
                balls.emplace_back(glm::dvec3(shade.chunk) * static_cast<double>(Constants::CHUNK_SIZE0) + glm::dvec3(shade.ball), static_cast<double>(shade.ball.w));
            }
        }
        header->list = list;
        header->count = shaded;
    }

    void MammalBuffer::setLight(const glm::vec3 &sunDir, const float moonAge) {
        within<Header>(shades)->light = {glm::packSnorm2x16({sunDir.x, sunDir.z}), glm::packSnorm2x16({sunDir.y, moonAge})};
    }
} // namespace merutilm::biome
