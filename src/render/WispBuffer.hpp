//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <array>
#include <vector>
#include <vulkan-helper/engine/Engine.hpp>
#include <vulkan-helper/engine/context/BufferContext.hpp>
#include "vegetation/Webs.hpp"
#include "wildlife/Herds.hpp"

namespace vkh = merutilm::vkh;

namespace merutilm::biome {

    /**
     * Thin things in the air near the camera, each a quad (wisps.glsl): the breath of the animals in the cold, and the webs of spiders.
     * Written anew in each frame, the frames in flight go on reading the lists before it.
     * Created before the pipeline that reads it.
     */
    class WispBuffer {
    public:
        // wisps.glsl
        static constexpr uint32_t CAPACITY = 96;
        static constexpr uint32_t MAX_WEBS = 12;

    private:
        /** Mirrors Wisp in wisps.glsl. */
        struct Wisp {
            // chunk of 64 m, w: 0 breath, 1 + 63 * how wet with dew web
            glm::ivec4 chunk;

            // m from its corner, w: radius (m)
            glm::vec4 place;

            // web: unit vector in its plane; w: 0 .. 1 how much there is of it
            glm::vec4 across;

            // web: unit vector in its plane; w: its dice, 0 .. 1
            glm::vec4 up;

            // web: Web::ends, two in one; w of the last: 1 if they are given
            std::array<glm::vec4, 3> ends;
        };
        static_assert(sizeof(Wisp) == 112, "stride of wisps.glsl");
        static constexpr uint32_t LISTS = 4;
        vkh::Core &core;
        vkh::BufferContext buffer{};
        uint32_t list = 0;
        uint32_t count = 0;
        static WispBuffer *current;

    public:
        explicit WispBuffer(vkh::Engine &engine);

        ~WispBuffer();

        WispBuffer(const WispBuffer &) = delete;
        WispBuffer &operator=(const WispBuffer &) = delete;
        WispBuffer(WispBuffer &&) = delete;
        WispBuffer &operator=(WispBuffer &&) = delete;

        [[nodiscard]] const vkh::BufferContext &getBuffer() const { return buffer; }

        /** The list of this frame, as first instance and count. */
        [[nodiscard]] uint32_t getFirst() const { return list * CAPACITY; }

        [[nodiscard]] uint32_t getCount() const { return count; }

        /** Once per frame. dew: 0 .. 1 on the webs, storm: 0 .. 1 (WeatherCycle::getLevel) */
        void write(const std::vector<Herds::Puff> &puffs, const std::vector<Web> &webs, const glm::dvec3 &camera, float dew, float storm);

        static WispBuffer &get();
    };
} // namespace merutilm::biome
