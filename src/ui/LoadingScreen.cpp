//
// Created by Claude Opus 5.6 on 2026-12-26.
//

#include "LoadingScreen.hpp"

#include <algorithm>
#include <cstdio>

namespace merutilm::biome::ui {

    void drawLoadingScreen(const uint32_t finished, const uint32_t total, const UiFonts &fonts, const float uiScale) {
        // nothing else is drawn in this frame and the swapchain image is not cleared: the background must cover it all
        ImDrawList &draw = *ImGui::GetForegroundDrawList();
        const ImVec2 size = ImGui::GetIO().DisplaySize;
        draw.AddRectFilled({0, 0}, size, IM_COL32_BLACK);

        const float fraction = total == 0 ? 1.0f : static_cast<float>(finished) / static_cast<float>(total);
        const ImVec2 bar = {420.0f * uiScale, 6.0f * uiScale};
        const ImVec2 corner = {(size.x - bar.x) * 0.5f, size.y * 0.5f};
        const float rounding = bar.y * 0.5f;
        draw.AddRectFilled(corner, {corner.x + bar.x, corner.y + bar.y}, ImGui::GetColorU32(Palette::PANEL_SOFT), rounding);
        if (finished > 0) {
            draw.AddRectFilled(corner, {corner.x + std::max(bar.x * fraction, bar.y), corner.y + bar.y},
                               ImGui::GetColorU32(Palette::ACCENT), rounding);
        }

        char text[64];
        std::snprintf(text, sizeof text, "셰이더 준비 중  %u / %u", finished, total);
        const float fontSize = FontSize::BODY * uiScale;
        const ImVec2 textSize = fonts.regular->CalcTextSizeA(fontSize, size.x, 0.0f, text);
        draw.AddText(fonts.regular, fontSize, {(size.x - textSize.x) * 0.5f, corner.y - textSize.y - 14.0f * uiScale},
                     ImGui::GetColorU32(Palette::TEXT), text);
    }
} // namespace merutilm::biome::ui
