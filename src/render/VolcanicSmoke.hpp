//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <future>
#include <glm/glm.hpp>
#include <vector>
#include <vulkan-helper/engine/Engine.hpp>
#include <vulkan-helper/engine/context/BufferContext.hpp>
#include "terrain/SmokePlumes.hpp"

namespace vkh = merutilm::vkh;

namespace merutilm::biome {

    /**
     * The plumes of the volcanoes around the camera, in a buffer for the passes of the clouds and of their shadow
     * (volcanic_smoke.glsl). Searched anew, in the background, after the camera moved on.
     * Created before the pipelines that read it.
     */
    class VolcanicSmoke {
    public:
        // volcanic_smoke.glsl
        static constexpr uint32_t MAX_PLUMES = 8;

    private:
        /** Header of the buffer; the lists follow. */
        struct Header {
            uint32_t list;
            uint32_t count;
            uint32_t unused[2];
        };

        // the frames in flight go on reading the list before the newest one
        static constexpr uint32_t LISTS = 4;
        static constexpr float DISTANCE = 50000.0f;
        vkh::Core &core;
        vkh::BufferContext buffer{};
        uint32_t list = 0;
        std::future<std::vector<SmokePlume>> pending = {};
        bool searched = false;
        uint32_t searchedSeed = 0;
        glm::vec2 searchedAt = {};
        static VolcanicSmoke *current;

    public:
        explicit VolcanicSmoke(vkh::Engine &engine);

        ~VolcanicSmoke();

        VolcanicSmoke(const VolcanicSmoke &) = delete;
        VolcanicSmoke &operator=(const VolcanicSmoke &) = delete;
        VolcanicSmoke(VolcanicSmoke &&) = delete;
        VolcanicSmoke &operator=(VolcanicSmoke &&) = delete;

        [[nodiscard]] const vkh::BufferContext &getBuffer() const { return buffer; }

        /** Once per frame: starts a search when the camera has moved on, and writes the list of a finished one. */
        void update(uint32_t seed, glm::vec2 camera);

        static VolcanicSmoke &get();

    private:
        /** Writes the plumes behind the list in use, then the header that switches to them. */
        void write(const std::vector<SmokePlume> &plumes);
    };
} // namespace merutilm::biome
