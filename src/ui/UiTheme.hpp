//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-27.
//

#pragma once
#include <imgui.h>

namespace merutilm::biome::ui {

    struct UiFonts {
        ImFont *regular = nullptr;
        ImFont *semiBold = nullptr;
    };

    /** The colours that follow the light of the moment, see themeAt. */
    struct Theme {
        ImVec4 accent = {};

        // mixed into the blurred landscape behind the menu
        ImVec4 shade = {};
    };

    /** What every function of the user interface needs. */
    struct UiContext {
        UiFonts fonts = {};
        Theme theme = {};

        // size of the window relative to 1920 x 1080
        float scale = 1.0f;
    };

    /** The colours that stay the same all day. */
    namespace Palette {
        static constexpr ImVec4 TEXT = {0.957f, 0.941f, 0.910f, 1.0f};
        static constexpr ImVec4 TEXT_DIM = {0.737f, 0.718f, 0.682f, 1.0f};
        static constexpr ImVec4 LINE = {0.957f, 0.941f, 0.910f, 0.25f};
        static constexpr ImVec4 OK = {0.55f, 0.85f, 0.60f, 1.0f};
        static constexpr ImVec4 BAD = {1.0f, 0.55f, 0.50f, 1.0f};
    } // namespace Palette

    /** Heights at 1080 lines; ImGui scales them (FontScaleMain), draw lists need them times UiContext::scale. */
    namespace FontSize {
        static constexpr float CLOCK = 92.0f;
        static constexpr float NUMBER = 64.0f;
        static constexpr float TITLE = 34.0f;
        static constexpr float ITEM = 22.0f;
        static constexpr float BODY = 20.0f;
        static constexpr float SMALL = 17.0f;
    } // namespace FontSize

    /**
     * Loads Pretendard (res/fonts).
     * ImGui >= 1.92 rasterizes glyphs on demand, so Hangul needs no glyph-range table.
     */
    UiFonts loadFonts();

    /** Spacing and colours of ImGui's own widgets; called before every frame, as the theme and the window size change. */
    void applyStyle(const UiContext &ui);

    /** sunHeight: sine of the sun's elevation; morning: before noon (sunrise and dusk have colours of their own). */
    Theme themeAt(float sunHeight, bool morning);
} // namespace merutilm::biome::ui
