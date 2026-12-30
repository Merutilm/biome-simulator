//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <cstdint>
#include <vector>
#include <glm/glm.hpp>
#include "DrainageBuffer.hpp"

namespace merutilm::biome {

    /** Which map: that of the land (world_map.comp) or that of the caves (cave_map.comp). */
    struct MapContent {
        bool passages = false;

        // land: m below the ground, the kinds of caves there are drawn over it, 0: none; caves: world y of the eye
        float level = 0;

        bool operator==(const MapContent &) const = default;
    };

    /** world_map.comp and cave_map.comp push constants: one tile of the map. */
    struct WorldMapPush {
        glm::vec2 corner; // world (x, z) of the first texel
        float texel;      // m
        uint32_t seed;
        glm::ivec2 target; // first texel in the picture
        float detail;      // m per texel of the finished map: exaggeration of the slopes, rivers

        // MapContent
        float level;
    };

    /** A tile on the window (pixels) and in the picture (texture coordinates). */
    struct MapQuad {
        glm::vec2 from, to;
        glm::vec2 uvFrom, uvTo;
    };

    /** The part of the world on the window. */
    struct MapArea {
        glm::dvec2 corner = {0, 0}; // world (x, z) of the upper left pixel
        glm::dvec2 window = {0, 0}; // pixels
        double metresPerPixel = 20;
    };

    /**
     * The map at one scale, in tiles that are kept while the view moves: a tile lies in the part of the picture given by
     * its place modulo the number of tiles, and is replaced only by one that is farther than the width of the layer.
     */
    class MapLayer {
    public:
        static constexpr int32_t TILE = 64; // texels

    private:
        struct Slot {
            glm::ivec2 tile = {0, 0};
            bool filled = false;

            // no other net of rivers changes the tile
            bool settled = false;
            uint32_t netVersion = 0;
        };

        // first texel in the picture
        glm::ivec2 origin;

        // tiles
        glm::ivec2 side;
        std::vector<Slot> slots;

        // m
        double texel = 0;
        uint32_t seed = 0;

        MapContent content = {};

        // tiles on the window
        glm::ivec2 first = {0, 0};
        glm::ivec2 last = {-1, -1};

    public:
        MapLayer(glm::ivec2 origin, glm::ivec2 side);

        /** Forgets the tiles if they belong to another scale or world, or show something else. */
        void prepare(double newTexel, uint32_t newSeed, const MapContent &newContent);

        /** The tiles on the window; at most as many as the layer holds. */
        void cover(const MapArea &area);

        /** Every tile on the window has been drawn. */
        [[nodiscard]] bool complete() const;

        /** Adds up to `most` tiles on the window that are missing, then those with old rivers; the nearest to the middle first. */
        void plan(size_t most, double detail, const DrainageBuffer &net, uint32_t netVersion, std::vector<WorldMapPush> &out);

        /** Adds the drawn tiles that lie on the window. pictureSize: texels. */
        void appendQuads(const MapArea &area, glm::vec2 pictureSize, std::vector<MapQuad> &out) const;

        [[nodiscard]] double getTexel() const { return texel; }

        [[nodiscard]] uint32_t getSeed() const { return seed; }

        [[nodiscard]] const MapContent &getContent() const { return content; }

    private:
        [[nodiscard]] size_t slotOf(glm::ivec2 tile) const;
    };
} // namespace merutilm::biome
