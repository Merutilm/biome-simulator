//
// Created by Claude Opus 5.5 on 2026-12-22.
//

#pragma once
#include <imgui.h>

namespace merutilm::biome::ui {

    struct UiFonts {
        ImFont *regular = nullptr;
        ImFont *semiBold = nullptr;
    };

    namespace Palette {
        static constexpr ImVec4 PANEL = {0.067f, 0.075f, 0.094f, 0.96f};
        static constexpr ImVec4 PANEL_SOFT = {0.105f, 0.115f, 0.140f, 1.0f};
        static constexpr ImVec4 LINE = {1.0f, 1.0f, 1.0f, 0.07f};
        static constexpr ImVec4 TEXT = {0.92f, 0.93f, 0.95f, 1.0f};
        static constexpr ImVec4 TEXT_DIM = {0.58f, 0.61f, 0.67f, 1.0f};
        static constexpr ImVec4 ACCENT = {0.36f, 0.58f, 1.0f, 1.0f};
        static constexpr ImVec4 ACCENT_SOFT = {0.36f, 0.58f, 1.0f, 0.18f};
        static constexpr ImVec4 OK = {0.40f, 0.85f, 0.55f, 1.0f};
        static constexpr ImVec4 BAD = {1.0f, 0.42f, 0.42f, 1.0f};
    } // namespace Palette

    namespace FontSize {
        static constexpr float BODY = 20.0f;
        static constexpr float SMALL = 16.0f;
        static constexpr float TITLE = 34.0f;
        static constexpr float SECTION = 15.0f;
    } // namespace FontSize

    /**
     * Loads Pretendard (res/fonts) and applies the dark theme. uiScale = output height / 1080.
     * ImGui >= 1.92 rasterizes glyphs on demand, so Hangul needs no glyph-range table.
     */
    UiFonts setupUi(float uiScale);
} // namespace merutilm::biome::ui
