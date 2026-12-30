//
// Created by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <functional>
#include <optional>
#include "../localization/TextKey.hpp"
#include "../render/WorldMap.hpp"
#include "MapCursor.hpp"
#include "UiTheme.hpp"

namespace merutilm::biome::ui {

    /** What the map screen shows. */
    struct MapStatus {
        VkDescriptorSet picture = VK_NULL_HANDLE;

        // the mountains that stand out of the clouds, with the same quads
        VkDescriptorSet summits = VK_NULL_HANDLE;

        // drawn in this order
        std::vector<MapQuad> quads = {};
        MapClouds clouds = {};

        // the kinds of caves are drawn over the land
        bool caves = false;

        // the map of the caves: world y of the eye it is drawn for
        std::optional<float> level = std::nullopt;

        // name of the weather at a place, world (x, z)
        std::function<TextKey(glm::vec2)> weatherAt = {};
        glm::dvec2 position = {0, 0}; // of the camera, world (x, z)
        float yaw = 0;
        uint32_t seed = 0;
        bool clickTeleports = false;

        // the clicked place is being worked out
        bool travelling = false;
    };

    /** What the mouse did in this frame. */
    struct MapActions {
        MapView view;                       // moved by dragging, scaled by the wheel
        std::optional<glm::dvec2> teleport; // clicked place, world (x, z)
    };

    /** The map over the whole window, with the camera, a scale and the place under the cursor. */
    MapActions drawMapScreen(const UiContext &ui, const MapView &view, const MapStatus &status, MapCursor &cursor);
} // namespace merutilm::biome::ui
