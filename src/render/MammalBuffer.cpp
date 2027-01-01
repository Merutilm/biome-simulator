//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#include "MammalBuffer.hpp"

#include <algorithm>
#include <cstdint>
#include <glm/gtc/packing.hpp>
#include <span>
#include <stdexcept>
#include <vulkan-helper/util/BufferImageContextUtils.hpp>
#include <vulkan-helper/util/ExecutableUtils.hpp>
#include "terrain/TerrainLayout.hpp"

namespace merutilm::biome {

    MammalBuffer *MammalBuffer::current = nullptr;

    MammalBuffer::MammalBuffer(vkh::Engine &engine, vkh::WindowContext &wc) :
        core(engine.getCore()), meshes(MammalMeshes::load(vkh::ExecutableUtils::getExecutableDirectory() / ".." / "res" / "mammals.bin")),
        instances(core, CAPACITY), bones(core, CAPACITY * static_cast<uint32_t>(BONES)), shades(core, SHADED, sizeof(Header)) {
        vertices = vkh::BufferImageContextUtils::bufferFromData(core, wc.getCommandPool(), std::as_bytes(std::span(meshes.getVertices())), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                                                VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_VERTEX_SHADER_BIT);
        indices = vkh::BufferImageContextUtils::bufferFromData(core, wc.getCommandPool(), std::as_bytes(std::span(meshes.getIndices())), VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                                                               VK_ACCESS_INDEX_READ_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT);
        current = this;
    }

    MammalBuffer::~MammalBuffer() {
        vkh::BufferContext::destroyContext(core, vertices);
        vkh::BufferContext::destroyContext(core, indices);
        if (current == this) current = nullptr;
    }

    MammalBuffer &MammalBuffer::get() {
        if (current == nullptr) throw std::runtime_error("MammalBuffer not created");
        return *current;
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
        const std::span<Instance> out = instances.next();
        const std::span<Rows> rows = bones.next();
        const std::span<Shade> shadow = shades.next();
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
                draws.push_back({.body = meshes.rangeOf(beast.mammal, last % MammalMeshes::DETAILS), .first = instances.getFirst() + static_cast<uint32_t>(i), .count = 0});
            }
            ++draws.back().count;
            if (shading > 0 && seen[i].away <= farthest && shaded < SHADED) {
                const Shade shade = shadeOf(beast, rig, pose);
                shadow[shaded++] = shade;
                balls.emplace_back(glm::dvec3(shade.chunk) * static_cast<double>(Constants::CHUNK_SIZE0) + glm::dvec3(shade.ball), static_cast<double>(shade.ball.w));
            }
        }
        auto &header = shades.header<Header>();
        header.list = shades.getList();
        header.count = shaded;
    }

    void MammalBuffer::setLight(const glm::vec3 &sunDir, const float moonAge) {
        shades.header<Header>().light = {glm::packSnorm2x16({sunDir.x, sunDir.z}), glm::packSnorm2x16({sunDir.y, moonAge})};
    }
} // namespace merutilm::biome
