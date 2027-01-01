//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <array>
#include <glm/glm.hpp>
#include <vulkan-helper/engine/Engine.hpp>
#include <vulkan-helper/engine/context/BufferContext.hpp>

namespace vkh = merutilm::vkh;

namespace merutilm::biome {

    /**
     * Prints of feet, hooves and paws in soft ground (footprints.glsl): a grid of cells of 1 m that repeats every CELLS m, each with
     * the newest SLOTS prints in it. The shader decides by the ground how deep they are and how long they last.
     * Created before the pipelines that read it.
     */
    class Footprints {
    public:
        enum class Kind : uint32_t { LEFT, RIGHT, HOOF, PAW, ROUND };

        // footprints.glsl
        static constexpr uint32_t CELLS = 64;
        static constexpr uint32_t SLOTS = 4;

    private:
        struct Print {
            // cell of the world (m)
            int32_t x;
            int32_t z;

            // bits 0 - 6, 7 - 13: place within the cell, 14 - 20: yaw, 21 - 23: Kind, 24 - 26: size, 27 - 31: depth, 0 = none
            uint32_t form;

            // s, scene time
            float time;
        };

        /** x: number of prints so far, yzw: Breakers::getTrace, for the same shader; the prints follow. */
        struct Header {
            uint32_t count;
            glm::vec3 shore;
        };
        vkh::Core &core;
        vkh::BufferContext buffer{};
        std::array<uint8_t, CELLS * CELLS> next = {};
        static Footprints *current;

    public:
        explicit Footprints(vkh::Engine &engine);

        ~Footprints();

        Footprints(const Footprints &) = delete;
        Footprints &operator=(const Footprints &) = delete;
        Footprints(Footprints &&) = delete;
        Footprints &operator=(Footprints &&) = delete;

        [[nodiscard]] const vkh::BufferContext &getBuffer() const { return buffer; }

        /** depth: 0 .. 1; time: scene time (s); size: 1 a boot, a hoof of 7 cm, a paw of 8 cm or a round foot of 15 cm. The oldest print of the cell makes room. */
        void add(double x, double z, float yaw, Kind kind, float depth, float time, float size = 1.0f);

        /** How far the sea has wet the beach and washed the prints away: Breakers::getTrace. */
        void setShore(const glm::vec3 &trace) const;

        static Footprints &get();
    };
} // namespace merutilm::biome
