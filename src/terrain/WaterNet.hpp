//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

namespace merutilm::biome {

    /** The tiles of terrain/Drainage.hpp in a square, put together as the shaders read them (WaterNet in density.glsl). */
    struct WaterNet {
        // the tile in the middle
        glm::ivec2 centre = {};
        uint32_t seed = 0;
        std::vector<glm::uvec4> words = {};

        /** No tiles: no water anywhere. */
        static WaterNet none() { return {.words = {glm::uvec4(0), glm::uvec4(0)}}; }

        /** Computes the tiles on several threads. side: tiles along a side of the square, odd. */
        static WaterNet assemble(glm::ivec2 centre, uint32_t seed, int32_t side);
    };
} // namespace merutilm::biome
