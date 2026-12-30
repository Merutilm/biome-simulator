//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <utility>
#include <vector>
#include <string>
#include <vulkan/vulkan.h>
#include "UiTheme.hpp"
#include "../app/SimSettings.hpp"
#include "../localization/TextKey.hpp"

namespace merutilm::biome::ui {

    /** Read-only facts the menu shows. */
    struct MenuStatus {
        uint32_t seed = 0;
        double positionX = 0;
        double positionZ = 0;

        // the last teleport request found no such place
        bool teleportFailed = false;

        // of the moment, and the height of the waves on the open sea (m)
        TextKey weather = TextKey::SKY_CLEAR;
        float waveHeight = 0;

        // the debug overlay is open: shows what is only for development
        bool debug = false;
        VkExtent2D outputExtent = {};
        VkExtent2D internalExtent = {};
        bool dlssAvailable = false;
        std::string dlssStatus = {};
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

    /** In the order of the tabs. */
    enum class OptionsTab : uint32_t { TIME, WORLD, GRAPHICS, CONTROLS, TELEPORT };

    /**
     * Esc options menu at the left side with one page per OptionsTab, TELEPORT only in the debug mode. The blurred landscape
     * behind it is drawn by present.frag (PanelSettings).
     */
    class OptionsMenu {
        OptionsTab tab = OptionsTab::TIME;

    public:
        // of the blurred landscape at 1080 lines: right end and the soft edge before it
        static constexpr float PANEL_WIDTH = 820.0f;
        static constexpr float PANEL_FADE = 260.0f;

        /** opacity < 1 while it opens or closes; open = false: takes no input any more. */
        MenuActions draw(SimSettings &settings, const UiContext &ui, const MenuStatus &status, float opacity, bool open);

        /** "time" | "world" | "teleport" | "graphics" | "controls" (capture hook) */
        void selectTab(const char *name) {
            const std::string n = name;
            if (n == "world") tab = OptionsTab::WORLD;
            else if (n == "teleport") tab = OptionsTab::TELEPORT;
            else if (n == "graphics") tab = OptionsTab::GRAPHICS;
            else if (n == "controls") tab = OptionsTab::CONTROLS;
            else tab = OptionsTab::TIME;
        }

    private:
        static void drawTime(const UiContext &ui, SimSettings::Time &time);

        static void drawWorld(const UiContext &ui, SimSettings::World &world, const MenuStatus &status, MenuActions &actions);

        /** One line per biome plus river, lake and ruin, each with the colour of its ground. */
        static void drawTeleport(const UiContext &ui, const MenuStatus &status, MenuActions &actions);

        void drawGraphics(const UiContext &ui, SimSettings::Graphics &graphics, const MenuStatus &status, MenuActions &actions);

        /** Exposure, colours and everything that glows. */
        static void drawPicture(const UiContext &ui, SimSettings::Graphics &graphics);

        static void drawLight(const UiContext &ui, SimSettings::Graphics &graphics);

        static void drawLens(const UiContext &ui, SimSettings::Graphics &graphics);

        /** Resolution, distances and what else costs time without changing the look. */
        void drawPerformance(const UiContext &ui, SimSettings::Graphics &graphics, const MenuStatus &status, MenuActions &actions);

        static void drawControls(const UiContext &ui, SimSettings::Controls &controls, SimSettings::Sound &sound, const MenuStatus &status);
    };

    /** F3 overlay: compact, translucent, top right. */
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

        // GPU ms per stage
        std::vector<std::pair<TextKey, double>> stages;
        double gpuTotalMs = 0;
        double cpuFrameMs = 0;
        double vramUsedMiB = 0;
        double vramBudgetMiB = 0;
        float cameraX = 0, cameraY = 0, cameraZ = 0;

        // m/s
        double cameraSpeed = 0;
        float hour = 0;
    };

    void drawDebugOverlay(const UiContext &ui, const DebugOverlayData &data);
} // namespace merutilm::biome::ui
