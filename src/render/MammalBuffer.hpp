//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#pragma once
#include <array>
#include <span>
#include <vector>
#include <vulkan-helper/engine/Engine.hpp>
#include <vulkan-helper/engine/context/BufferContext.hpp>
#include <vulkan-helper/engine/context/WindowContext.hpp>
#include "wildlife/Herds.hpp"
#include "wildlife/MammalMeshes.hpp"
#include "wildlife/MammalRig.hpp"

namespace vkh = merutilm::vkh;

namespace merutilm::biome {

    /**
     * The bodies of the mammals, and where the ones of the moment and their bones are (mammals.vert). The lists are written
     * anew in each frame, the frames in flight go on reading the ones before them. The nearest ones also shade the ground
     * (mammal_shades.glsl). Created before the pipelines that read it.
     */
    class MammalBuffer {
    public:
        static constexpr uint32_t CAPACITY = Herds::MAX_BEASTS;

        // mammal_shades.glsl
        static constexpr uint32_t SHADED = 12;

        /** The same body several times. */
        struct Draw {
            MammalMeshes::Range body;
            uint32_t first;
            uint32_t count;
        };

    private:
        /** Mirrors MammalInstance in mammals.vert. */
        struct Instance {
            // chunk of 64 m, w: 1 male + 2 spotted + 256 * how far the lids are closed (0 .. 255)
            glm::ivec4 chunk;

            // m from its corner, w: scale
            glm::vec4 place;

            // m/s, w: how white in winter
            glm::vec4 velocity;

            // colour, w: yaw
            glm::vec4 tint;
        };

        /** Rows of a matrix; mirrors mammals.vert. */
        using Rows = std::array<glm::vec4, 3>;

        /** Mirrors MammalShade in mammal_shades.glsl. */
        struct Shade {
            // chunk of 64 m
            glm::ivec4 chunk;

            // of a ball around the animal, m from the corner of the chunk; w: radius
            glm::vec4 ball;

            // both ends of each piece of the body, m from the middle of the ball; w: radius
            std::array<glm::vec4, 2 * MammalRig::CAPSULES> pieces;
        };

        /** The shades follow. */
        struct Header {
            // in use, and the animals in it
            uint32_t list;
            uint32_t count;

            // direction of the sun: x, z and y, and the age of the moon (0 .. 1)
            std::array<uint32_t, 2> light;
        };
        static_assert(sizeof(Instance) == 64 && sizeof(Rows) == 48 && sizeof(Shade) == 576, "strides of the shaders");
        static constexpr uint32_t LISTS = 4;
        vkh::Core &core;
        MammalMeshes meshes;
        vkh::BufferContext vertices{};
        vkh::BufferContext indices{};
        vkh::BufferContext instances{};
        vkh::BufferContext bones{};
        vkh::BufferContext shades{};
        std::vector<Draw> draws = {};

        // around each animal of the newest list of shades: its middle in the world, w: radius (m)
        std::vector<glm::dvec4> balls = {};
        uint32_t list = 0;
        static MammalBuffer *current;

    public:
        explicit MammalBuffer(vkh::Engine &engine, vkh::WindowContext &wc);

        ~MammalBuffer();

        MammalBuffer(const MammalBuffer &) = delete;
        MammalBuffer &operator=(const MammalBuffer &) = delete;
        MammalBuffer(MammalBuffer &&) = delete;
        MammalBuffer &operator=(MammalBuffer &&) = delete;

        [[nodiscard]] const vkh::BufferContext &getVertices() const { return vertices; }

        [[nodiscard]] const vkh::BufferContext &getIndices() const { return indices; }

        [[nodiscard]] const vkh::BufferContext &getInstances() const { return instances; }

        [[nodiscard]] const vkh::BufferContext &getBones() const { return bones; }

        [[nodiscard]] const vkh::BufferContext &getShades() const { return shades; }

        [[nodiscard]] const std::vector<Draw> &getDraws() const { return draws; }

        [[nodiscard]] const std::vector<glm::dvec4> &getBalls() const { return balls; }

        /** Once per frame. forward: where the camera looks; time: scene time (s) */
        void write(const std::vector<Beast> &beasts, const glm::dvec3 &camera, const glm::vec3 &forward, double time);

        /** What the animals shade against. moonAge: 0 .. 1 */
        void setLight(const glm::vec3 &sunDir, float moonAge);

        static MammalBuffer &get();

    private:
        /** Memory that the shaders read and the CPU writes. */
        [[nodiscard]] vkh::BufferContext mapped(VkDeviceSize size) const;

        /** Memory of the GPU with these data in it. */
        [[nodiscard]] vkh::BufferContext uploaded(vkh::CommandPool &commandPool, std::span<const std::byte> data, VkBufferUsageFlags usage) const;

        /** Degree of detail for a height that looks so large (share of the distance). */
        static size_t detailFor(double looks);

        [[nodiscard]] static Shade shadeOf(const Beast &beast, const MammalRig &rig, const MammalRig::Pose &pose);
    };
} // namespace merutilm::biome
