//
// Created by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <vector>
#include <glm/glm.hpp>
#include <vulkan-helper/engine/Engine.hpp>
#include <vulkan-helper/engine/context/ImageContext.hpp>
#include "MapLayer.hpp"

namespace vkh = merutilm::vkh;

namespace merutilm::biome {

    class CPCWorldMap;
    class CPCMapClouds;

    /** map_clouds.comp push constants. */
    struct MapCloudsPush {
        glm::vec2 corner; // world (x, z) of the first texel
        float texel;      // m
        uint32_t seed;
        float time;  // s
        float storm; // 0 .. 1 everywhere, -1: fronts, -2: none
    };

    /** The clouds as a picture over the window. */
    struct MapClouds {
        VkDescriptorSet picture = VK_NULL_HANDLE;

        // of the lower right corner of the window; the upper left one is 0, 0
        glm::vec2 uv = {1, 1};
        bool visible = false;
    };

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
        static constexpr uint32_t WIDTH = MapLayer::TILE * SIDE.x;
        static constexpr uint32_t HEIGHT = MapLayer::TILE * (2 * SIDE.y + COARSE_SIDE.y);

        // tiles of a frame: about 5 ms on an RTX 3050 at most, fewer while the frames take longer than SLOW_FRAME seconds
        static constexpr size_t MIN_TILES = 6, MAX_TILES = 32;
        static constexpr double SLOW_FRAME = 0.02;

        // m per texel of the map of the caves at least: they have no finer details
        static constexpr double FINEST_PASSAGES = 0.5;

        // scale of the last map to that of the new one while it is worth showing
        static constexpr double MIN_SCALING = 0.25, MAX_SCALING = COARSE_STEP;

        vkh::Engine &engine;
        vkh::ImageContext image{};

        // pixels of the window per texel of the clouds, more in a window larger than the picture
        static constexpr double CLOUD_STEP = 4;
        static constexpr glm::ivec2 CLOUD_SIZE = {480, 304};
        vkh::ImageContext clouds{};
        VkDescriptorSet cloudTexture = VK_NULL_HANDLE;
        MapCloudsPush sky = {};
        bool cloudy = false;
        bool cloudsFilled = false;

        // what getQuads was asked for in this frame: the clouds have to lie on it
        MapArea shown = {};

        // around the middle of the map, which may lie far from the player
        DrainageBuffer waterNet;
        uint32_t netVersion = 0;

        // the picture without its alpha, which tells the summits above the clouds
        VkImageView opaque = VK_NULL_HANDLE;

        // owned by the ImGui backend
        VkDescriptorSet texture = VK_NULL_HANDLE;
        VkDescriptorSet summits = VK_NULL_HANDLE;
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

        [[nodiscard]] const vkh::ImageContext &getCloudImage() const { return clouds; }

        [[nodiscard]] const vkh::BufferContext &getWaterNet() const { return waterNet.getBuffer(); }

        /** The map covers the whole window (pixels). Chooses the tiles that the next frame draws. */
        void setView(const MapView &view, glm::dvec2 window, uint32_t seed, const MapContent &content);

        /** Everything on the window has been drawn as the last setView wanted it. */
        [[nodiscard]] bool isComplete() const { return planned.empty() && current.complete(); }

        /** Shows the caves: the pass of cmdUpdate has to be that of cave_map.comp. */
        [[nodiscard]] bool showsPassages() const { return current.getContent().passages; }

        /** Records the drawing of the chosen tiles with the barriers around it. */
        void cmdUpdate(VkCommandBuffer cbh, uint32_t frameIndex, CPCWorldMap &pass);

        /** After setView. storm: as in MapCloudsPush */
        void setClouds(bool visible, float time, float storm);

        /** Records the drawing of all the clouds: they move. */
        void cmdUpdateClouds(VkCommandBuffer cbh, uint32_t frameIndex, CPCMapClouds &pass);

        /** To be drawn over getQuads of the same frame; like getTexture only after the ImGui context was created. */
        [[nodiscard]] MapClouds getClouds();

        /** For ImGui; only after the ImGui context was created. */
        [[nodiscard]] VkDescriptorSet getTexture();

        /** The same picture, but only the mountains that keep the clouds away: to be drawn over the clouds with getQuads. */
        [[nodiscard]] VkDescriptorSet getSummits();

        /** What to draw for the view, in this order. */
        [[nodiscard]] std::vector<MapQuad> getQuads();

    private:
        /** Pixels of the window per texel of the clouds. */
        [[nodiscard]] double cloudStep() const { return std::max({CLOUD_STEP, shown.window.x / CLOUD_SIZE.x, shown.window.y / CLOUD_SIZE.y}); }

        [[nodiscard]] vkh::ImageContext createPicture(VkExtent3D extent) const;

        /** A view of the map whose alpha is always 1. */
        [[nodiscard]] VkImageView createOpaqueView() const;

        /** Fits tilesPerFrame to the time since the last frame. */
        void adaptToSpeed();
    };
} // namespace merutilm::biome
