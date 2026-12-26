//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-26.
//

#pragma once
#include <utility>
#include <vector>
#include <string>
#include <vulkan/vulkan.h>
#include "UiTheme.hpp"
#include "../app/SimSettings.hpp"

namespace merutilm::biome::ui {

    /** Read-only facts the menu shows. */
    struct MenuStatus {
        uint32_t seed = 0;
        double positionX = 0;
        double positionZ = 0;
        uint64_t triangles = 0;
        bool validationPassed = false;
        bool teleportFailed = false; // the last teleport request found no such place
        VkExtent2D outputExtent = {};
        VkExtent2D internalExtent = {};
        bool dlssAvailable = false;
        const char *dlssStatus = "";
    };

    /** What the user asked for this frame; the app applies it. */
    struct MenuActions {
        bool resume = false;
        bool quit = false;
        bool regenerate = false;
        bool renderScaleChanged = false;
        bool treeLineup = false;
        const char *teleport = nullptr; // place for BiomeSimApp::teleport (static string)
    };

    /** Esc options menu: dims the frame, centred panel, tabs 시간 / 월드 / 이동 / 그래픽 / 조작. */
    class OptionsMenu {
        enum class Tab { TIME, WORLD, TELEPORT, GRAPHICS, CONTROLS };
        Tab tab = Tab::TIME;
        int renderScalePercent = 100;

    public:
        MenuActions draw(SimSettings &settings, const UiFonts &fonts, const MenuStatus &status, float uiScale);

        /** "time" | "world" | "teleport" | "graphics" | "controls" (capture hook) */
        void selectTab(const char *name) {
            const std::string n = name;
            if (n == "world") tab = Tab::WORLD;
            else if (n == "teleport") tab = Tab::TELEPORT;
            else if (n == "graphics") tab = Tab::GRAPHICS;
            else if (n == "controls") tab = Tab::CONTROLS;
            else tab = Tab::TIME;
        }

    private:
        void drawTime(SimSettings::Time &time, float uiScale) const;

        void drawWorld(SimSettings::World &world, const MenuStatus &status, MenuActions &actions, float uiScale) const;

        /** One button per biome plus river and lake. */
        static void drawTeleport(const MenuStatus &status, MenuActions &actions, float uiScale);

        void drawGraphics(SimSettings::Graphics &graphics, const MenuStatus &status, MenuActions &actions,
                          float uiScale);

        static void drawControls(SimSettings::Controls &controls, float uiScale);
    };

    /** F3 overlay: compact, translucent, top-left. */
    struct DebugOverlayData {
        std::string deviceName;
        uint32_t levels = 0;
        uint32_t resident = 0;
        uint32_t meshed = 0;
        uint32_t visible = 0;
        uint32_t queued = 0;
        uint64_t triangles = 0;
        double poolUsedPercent = 0;
        double lastBatchMs = 0;
        uint32_t lastBatchChunks = 0;
        bool validationPassed = false;
        float maxAbsDiff = 0;
        double sceneMs = 0;
        double presentMs = 0;
        double uiMs = 0;
        std::vector<std::pair<const char *, double>> stages; // GPU ms per stage
        double gpuTotalMs = 0;
        double cpuFrameMs = 0;
        double vramUsedMiB = 0;
        double vramBudgetMiB = 0;
        float cameraX = 0, cameraY = 0, cameraZ = 0;
        float hour = 0;
    };

    void drawDebugOverlay(const DebugOverlayData &data, const UiFonts &fonts, float uiScale);
} // namespace merutilm::biome::ui
