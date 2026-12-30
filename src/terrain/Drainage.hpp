//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <cstdint>
#include <glm/glm.hpp>
#include <span>
#include <vector>

/**
 * The net of the streams and rivers: water runs from node to node (one in every square of NODE_SPACING) down to the sea or
 * to a lake without an outlet, joins on its way and starts in lakes. Computed once per tile and kept; a pure function of the
 * seed. The GPU gets the same numbers in a buffer (render/DrainageBuffer.hpp).
 */
namespace merutilm::biome::calc {

    /** A straight piece of a channel (Segment in shaders/include/density.glsl). */
    struct ChannelSegment {
        glm::vec2 from = {};
        glm::vec2 to = {};

        // m, level of the water and half its width at both ends
        glm::vec2 level = {};
        glm::vec2 halfWidth = {};

        // m along the channel to the lip of the nearest waterfall at both ends, > 0 above it; far more than 24 without one
        glm::vec2 lip = {1e6f, 1e6f};

        // m, levels of the water above and below that waterfall
        float upper = 0;
        float lower = 0;

        // the same for all pieces between two nodes, which follow each other in the lists
        uint32_t channel = 0;
        uint32_t unused[3] = {};
    };

    static_assert(sizeof(ChannelSegment) == 64);

    /** A lake (Lake in shaders/include/density.glsl). */
    struct Lake {
        glm::vec2 centre = {};
        float radius = 0;
        float level = 0;
    };

    /** The lip of a waterfall on the centre line of its channel, before channel_warp. */
    struct ChannelLip {
        glm::vec2 xz = {};

        // against the flow, unit length
        glm::vec2 upstream = {1.0f, 0.0f};
        float upper = 0;
        float lower = 0;
        float halfWidth = 0;
    };

    // m between two nodes, m of a bin (a square with lists of what is near), and their number along a tile
    inline constexpr float NODE_SPACING = 1536.0f;
    inline constexpr float WATER_BIN = 512.0f;
    inline constexpr int32_t TILE_NODES = 16;
    inline constexpr int32_t TILE_BINS = 48;
    inline constexpr float WATER_TILE = NODE_SPACING * TILE_NODES;

    /** Channels and lakes of a square of WATER_TILE and around it. */
    struct WaterTile {
        struct Bin {
            uint32_t firstChannel = 0;
            uint32_t channels = 0;
            uint32_t firstLake = 0;
            uint32_t lakes = 0;
        };

        std::vector<ChannelSegment> segments = {};
        std::vector<Lake> lakes = {};

        // numbers of segments and of lakes, bin after bin
        std::vector<uint32_t> channelList = {};
        std::vector<uint32_t> lakeList = {};
        std::vector<Bin> bins = {};

        // those that lie in the tile
        std::vector<ChannelLip> lips = {};
    };

    /** The tile of a square; the first call for it takes some 10 ms or more, from any thread. It stays valid. */
    const WaterTile &water_tile(glm::ivec2 tile, uint32_t seed);

    /** What lies around a point. */
    struct WaterNearby {
        const WaterTile *tile = nullptr;
        std::span<const uint32_t> channels = {};
        std::span<const uint32_t> lakes = {};

        [[nodiscard]] bool empty() const { return channels.empty() && lakes.empty(); }
    };

    inline WaterNearby water_nearby(const glm::vec2 xz, const uint32_t seed) {
        const glm::ivec2 at = glm::ivec2(glm::floor(xz / WATER_TILE));

        // the points come in rows: mostly the same tile as before
        struct Last {
            const WaterTile *tile = nullptr;
            glm::ivec2 at = {};
            uint32_t seed = 0;
        };
        thread_local Last last;
        if (last.tile == nullptr || last.at != at || last.seed != seed) last = {&water_tile(at, seed), at, seed};
        const glm::ivec2 bin = glm::clamp(glm::ivec2(glm::floor((xz - glm::vec2(at) * WATER_TILE) / WATER_BIN)), 0, TILE_BINS - 1);
        const WaterTile::Bin &list = last.tile->bins[bin.y * TILE_BINS + bin.x];
        return {.tile = last.tile,
                .channels = std::span(last.tile->channelList).subspan(list.firstChannel, list.channels),
                .lakes = std::span(last.tile->lakeList).subspan(list.firstLake, list.lakes)};
    }
} // namespace merutilm::biome::calc
