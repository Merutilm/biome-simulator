//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <future>
#include <optional>
#include <glm/glm.hpp>
#include "../terrain/CaveBiome.hpp"
#include "../terrain/Passages.hpp"

namespace merutilm::biome::ui {

    /** m below the ground, where the map shows the kinds of caves: in the upper part, below the entrances. */
    inline constexpr float MAP_CAVE_DEPTH = 120.0f;

    /** What lies at a place of the map. */
    struct MapPlace {
        glm::vec2 xz = {0, 0};
        uint32_t seed = 0;

        // m
        float height = 0;
        Biome biome = {};

        // the most common kind at MAP_CAVE_DEPTH, or in the passage
        CaveBiome cave = {};

        // on the map of the caves: world y of the eye, and the passage around it
        std::optional<float> level = std::nullopt;
        Passage passage = {};
    };

    /** Reads the place under the cursor on another thread: the rivers of a new region take up to a second. */
    class MapCursor {
        std::future<MapPlace> pending = {};
        std::optional<MapPlace> latest = std::nullopt;

    public:
        /**
         * The last place read, usually that of the frame before; nothing until the first one is there.
         * rivers: false where the map shows none. level: of the map of the caves
         */
        const std::optional<MapPlace> &follow(glm::vec2 xz, uint32_t seed, bool rivers, std::optional<float> level);

    private:
        [[nodiscard]] static MapPlace read(glm::vec2 xz, uint32_t seed, bool rivers);

        [[nodiscard]] static MapPlace readPassage(glm::vec2 xz, uint32_t seed, float level);

        [[nodiscard]] static CaveBiome commonest(const CaveShares &caves);
    };
} // namespace merutilm::biome::ui
