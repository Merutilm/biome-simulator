//
// Created by Claude Opus 5.6 on 2026-12-26.
//

#include "LoadingScreen.hpp"

#include <algorithm>
#include <cstdio>

namespace merutilm::biome::ui {

    float loadingFraction(const std::span<const LoadingStage> stages) {
        float sum = 0;
        for (const LoadingStage &s: stages) {
            if (s.total > 0) sum += s.share * static_cast<float>(s.finished) / static_cast<float>(s.total);
        }
        return std::min(sum, 1.0f);
    }

    void drawLoadingScreen(const float fraction, const std::span<const LoadingStage> stages, const UiFonts &fonts, const float uiScale) {
        // nothing else is drawn in this frame and the swapchain image is not cleared: the background must cover it all
        ImDrawList &draw = *ImGui::GetForegroundDrawList();
        const ImVec2 size = ImGui::GetIO().DisplaySize;
        draw.AddRectFilled({0, 0}, size, IM_COL32_BLACK);

        const ImVec2 bar = {420.0f * uiScale, 6.0f * uiScale};
        const ImVec2 corner = {(size.x - bar.x) * 0.5f, size.y * 0.45f};
        const float rounding = bar.y * 0.5f;
        draw.AddRectFilled(corner, {corner.x + bar.x, corner.y + bar.y}, ImGui::GetColorU32(Palette::PANEL_SOFT), rounding);
        if (fraction > 0) {
            draw.AddRectFilled(corner, {corner.x + std::max(bar.x * fraction, bar.y), corner.y + bar.y},
                               ImGui::GetColorU32(Palette::ACCENT), rounding);
        }

        char text[64];
        const auto width = [&size](ImFont *font, const float fontSize, const char *string) {
            return font->CalcTextSizeA(fontSize, size.x, 0.0f, string).x;
        };
        std::snprintf(text, sizeof text, "%d %%", static_cast<int>(fraction * 100.0f));
        const float title = FontSize::TITLE * uiScale;
        draw.AddText(fonts.semiBold, title, {(size.x - width(fonts.semiBold, title, text)) * 0.5f, corner.y - title - 18.0f * uiScale},
                     ImGui::GetColorU32(Palette::TEXT), text);

        const float line = FontSize::BODY * uiScale;
        float y = corner.y + bar.y + 24.0f * uiScale;
        for (const LoadingStage &s: stages) {
            const bool done = s.total > 0 && s.finished >= s.total;
            const bool running = s.total > 0 && !done;
            const ImU32 color = ImGui::GetColorU32(running ? Palette::TEXT : Palette::TEXT_DIM);
            draw.AddText(fonts.regular, line, {corner.x, y}, color, s.name);
            if (done) {
                std::snprintf(text, sizeof text, "완료");
            } else if (running) {
                std::snprintf(text, sizeof text, "%u / %u", s.finished, s.total);
            } else {
                std::snprintf(text, sizeof text, "대기");
            }
            draw.AddText(fonts.regular, line, {corner.x + bar.x - width(fonts.regular, line, text), y},
                         done ? ImGui::GetColorU32(Palette::OK) : color, text);
            y += line * 1.6f;
        }
    }
} // namespace merutilm::biome::ui
