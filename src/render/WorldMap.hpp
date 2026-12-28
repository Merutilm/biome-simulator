//
// Created by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <chrono>
#include <vector>
#include <glm/glm.hpp>
#include <vulkan-helper/engine/Engine.hpp>
#include <vulkan-helper/engine/context/ImageContext.hpp>
#include "MapLayer.hpp"

namespace vkh = merutilm::vkh;

namespace merutilm::biome {

    class CPCWorldMap;

    /** What the map shows. North (-z) is up, east (+x) is right. */
    struct MapView {
        glm::dvec2 centre = {0, 0}; // world (x, z)
        double metresPerPixel = 20; // of the window
    };

    /**
     * Picture of the terrain relief (WORLD_MAP_DESIGN.md). It is made of tiles that are kept while the map moves; a frame
     * draws only some of the missing ones. Until they are there, a coarse map and that of the last scale show through.
     */
    class WorldMap {
        // tiles: enough for 1920 x 1200 texels at any place
        static constexpr glm::ivec2 SIDE = {32, 20};
        static constexpr glm::ivec2 COARSE_SIDE = {6, 5};

        // texels of the map per texel of the coarse one
        static constexpr double COARSE_STEP = 8;
        static constexpr int WIDTH = MapLayer::TILE * SIDE.x;
        static constexpr int HEIGHT = MapLayer::TILE * (2 * SIDE.y + COARSE_SIDE.y);

        // tiles of a frame: about 5 ms on an RTX 3050 at most, fewer while the frames take longer than SLOW_FRAME seconds
        static constexpr size_t MIN_TILES = 6, MAX_TILES = 32;
        static constexpr double SLOW_FRAME = 0.02;

        // scale of the last map to that of the new one while it is worth showing
        static constexpr double MIN_SCALING = 0.25, MAX_SCALING = COARSE_STEP;

        vkh::Engine &engine;
        vkh::ImageContext image{};

        // around the middle of the map, which may lie far from the player
        DrainageBuffer waterNet;
        uint32_t netVersion = 0;

        // owned by the ImGui backend
        VkDescriptorSet texture = VK_NULL_HANDLE;
        MapLayer coarse;
        MapLayer last;
        MapLayer current;
        MapArea area = {};

        // tiles that a frame may draw now
        size_t tilesPerFrame = MAX_TILES;
        std::chrono::steady_clock::time_point lastFrame = {};

        // tiles to draw in the next frame
        std::vector<WorldMapPush> planned = {};
        bool filled = false;

    public:
        WorldMap(vkh::Engine &engine, vkh::WindowContext &wc);

        ~WorldMap();

        WorldMap(const WorldMap &) = delete;
        WorldMap &operator=(const WorldMap &) = delete;
        WorldMap(WorldMap &&) = delete;
        WorldMap &operator=(WorldMap &&) = delete;

        [[nodiscard]] const vkh::ImageContext &getImage() const { return image; }

        [[nodiscard]] const vkh::BufferContext &getWaterNet() const { return waterNet.getBuffer(); }

        /** The map covers the whole window (pixels). Chooses the tiles that the next frame draws. */
        void setView(const MapView &view, glm::dvec2 window, uint32_t seed);

        /** Records the drawing of the chosen tiles with the barriers around it. */
        void cmdUpdate(VkCommandBuffer cbh, uint32_t frameIndex, CPCWorldMap &pass);

        /** For ImGui; only after the ImGui context was created. */
        [[nodiscard]] VkDescriptorSet getTexture();

        /** What to draw for the view, in this order. */
        [[nodiscard]] std::vector<MapQuad> getQuads() const;

    private:
        /** Fits tilesPerFrame to the time since the last frame. */
        void adaptToSpeed();
    };
} // namespace merutilm::biome
