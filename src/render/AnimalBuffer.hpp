//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <array>
#include <vulkan-helper/engine/Engine.hpp>
#include <vulkan-helper/engine/context/BufferContext.hpp>
#include "wildlife/AnimalMeshes.hpp"
#include "wildlife/Wildlife.hpp"

namespace vkh = merutilm::vkh;

namespace merutilm::biome {

    /**
     * The animals of the moment (animals.glsl) and the bodies they are drawn with. The list is written anew in each frame,
     * the frames in flight go on reading the ones before it. The deer in it also shade the ground.
     * Created before the pipelines that read it.
     */
    class AnimalBuffer {
    public:
        // animals.glsl
        static constexpr uint32_t CAPACITY = Wildlife::MAX_DEER + Wildlife::MAX_BIRDS + Wildlife::MAX_FISH;
        static constexpr uint32_t SHADED = 12;

        /** The animals of one kind in the list, as first instance and count. */
        struct Draw {
            AnimalMeshes::Range vertices;
            uint32_t first;
            uint32_t count;
        };

    private:
        struct Header {
            uint32_t list;

            // of the nearest deer at the start of the list
            uint32_t shading;
            uint32_t unused[2];
        };

        /** Mirrors AnimalInstance in animals.glsl. */
        struct Instance {
            // chunk of 64 m, w: AnimalKind, + 16 with antlers
            glm::ivec4 chunk;

            // m from its corner, w: scale
            glm::vec4 place;

            // m/s, w: phase
            glm::vec4 velocity;

            // yaw, pitch, roll, effort
            glm::vec4 pose;

            // rgb, w: head
            glm::vec4 colour;
        };
        static_assert(sizeof(Instance) == 80 && sizeof(AnimalVertex) == 32, "strides of animals.glsl and animals.vert");
        static constexpr uint32_t LISTS = 4;
        vkh::Core &core;
        vkh::BufferContext instances{};
        vkh::BufferContext vertices{};
        std::array<AnimalMeshes::Range, 3> ranges = {};
        std::array<Draw, 3> draws = {};
        uint32_t list = 0;
        static AnimalBuffer *current;

    public:
        explicit AnimalBuffer(vkh::Engine &engine);

        ~AnimalBuffer();

        AnimalBuffer(const AnimalBuffer &) = delete;
        AnimalBuffer &operator=(const AnimalBuffer &) = delete;
        AnimalBuffer(AnimalBuffer &&) = delete;
        AnimalBuffer &operator=(AnimalBuffer &&) = delete;

        [[nodiscard]] const vkh::BufferContext &getInstances() const { return instances; }

        [[nodiscard]] const vkh::BufferContext &getVertices() const { return vertices; }

        [[nodiscard]] const std::array<Draw, 3> &getDraws() const { return draws; }

        /** Once per frame. animals: sorted by kind, see Wildlife::getAnimals. */
        void write(const std::vector<Animal> &animals, const glm::dvec3 &camera);

        static AnimalBuffer &get();
    };
} // namespace merutilm::biome
