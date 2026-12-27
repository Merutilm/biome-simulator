//
// Created by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <glm/glm.hpp>
#include <vulkan-helper/engine/Engine.hpp>
#include <vulkan-helper/engine/context/ImageContext.hpp>
#include "DrainageBuffer.hpp"

namespace vkh = merutilm::vkh;

namespace merutilm::biome {

    class CPCWorldMap;

    /** What the map shows. North (-z) is up, east (+x) is right. */
    struct MapView {
        glm::dvec2 centre = {0, 0}; // world (x, z)
        double metresPerPixel = 20; // of the window
    };

    /** world_map.comp push constants: the texels to draw. */
    struct WorldMapPush {
        glm::vec2 corner; // world (x, z) of the first texel
        float texel;      // m
        uint32_t seed;
        glm::ivec2 size;

        bool operator==(const WorldMapPush &) const = default;
    };

    /** Picture of the terrain relief (WORLD_MAP_DESIGN.md), drawn again only when the view changes. */
    class WorldMap {
    public:
        static constexpr int WIDTH = 1920;
        static constexpr int HEIGHT = 1200;

    private:
        vkh::Engine &engine;
        vkh::ImageContext image{};

        // around the middle of the map, which may lie far from the player
        DrainageBuffer waterNet;
        VkDescriptorSet texture = VK_NULL_HANDLE; // owned by the ImGui backend
        WorldMapPush wanted = {};
        WorldMapPush drawn = {};
        bool filled = false;

        // the net has changed since the picture was drawn
        bool stale = false;

    public:
        WorldMap(vkh::Engine &engine, vkh::WindowContext &wc);

        ~WorldMap();

        WorldMap(const WorldMap &) = delete;
        WorldMap &operator=(const WorldMap &) = delete;
        WorldMap(WorldMap &&) = delete;
        WorldMap &operator=(WorldMap &&) = delete;

        [[nodiscard]] const vkh::ImageContext &getImage() const { return image; }

        [[nodiscard]] const vkh::BufferContext &getWaterNet() const { return waterNet.getBuffer(); }

        /** The map covers the whole window (pixels). */
        void setView(const MapView &view, glm::dvec2 window, uint32_t seed);

        /** Records the drawing of the view with the barriers around it; nothing if the picture is up to date. */
        void cmdUpdate(VkCommandBuffer cbh, uint32_t frameIndex, CPCWorldMap &pass);

        /** For ImGui::Image; only after the ImGui context was created. */
        [[nodiscard]] VkDescriptorSet getTexture();

        /** Texture coordinates of the lower right corner of the window. */
        [[nodiscard]] glm::vec2 getUsedPart() const { return glm::vec2(wanted.size) / glm::vec2(WIDTH, HEIGHT); }
    };
} // namespace merutilm::biome
