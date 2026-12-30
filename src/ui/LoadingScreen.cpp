//
// Created by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "LoadingScreen.hpp"
#include "../localization/Localization.hpp"
#include "UiWidgets.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <glm/glm.hpp>

namespace merutilm::biome::ui {

    float loadingFraction(const std::span<const LoadingStage> stages) {
        float sum = 0;
        for (const LoadingStage &s: stages) {
            if (s.total > 0) sum += s.share * static_cast<float>(s.finished) / static_cast<float>(s.total);
        }
        return std::min(sum, 1.0f);
    }

    const LoadingStage &currentStage(const std::span<const LoadingStage> stages) {
        const auto open = std::ranges::find_if(stages, [](const LoadingStage &s) { return s.total == 0 || s.finished < s.total; });
        return open == stages.end() ? stages.back() : *open;
    }

    void drawLoadingScreen(const UiContext &ui, const float fraction, const std::span<const LoadingStage> stages, const float opacity) {
        // nothing else is drawn while loading and the swapchain image is not cleared: the background must cover it all
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, opacity);
        ImDrawList &draw = *ImGui::GetForegroundDrawList();
        const ImVec2 size = ImGui::GetIO().DisplaySize;
        const float horizon = size.y * 0.574f;
        const float left = size.x * 0.5f - 400.0f * ui.scale, right = size.x * 0.5f + 400.0f * ui.scale;
        const float sun = left + (right - left) * fraction;

        // from the first light to the sunrise
        const auto dawn = [&](const glm::vec3 &from, const glm::vec3 &to) {
            const glm::vec3 c = glm::mix(from, to, fraction);
            return ImGui::GetColorU32(ImVec4(c.r, c.g, c.b, 1.0f));
        };
        const ImU32 top = dawn({0.035f, 0.045f, 0.085f}, {0.115f, 0.150f, 0.250f});
        const ImU32 bottom = dawn({0.090f, 0.100f, 0.160f}, {0.430f, 0.360f, 0.400f});
        const ImU32 near = dawn({0.030f, 0.032f, 0.045f}, {0.085f, 0.075f, 0.085f});
        const ImU32 ground = dawn({0.018f, 0.020f, 0.030f}, {0.035f, 0.036f, 0.048f});
        draw.AddRectFilledMultiColor({0, 0}, {size.x, horizon}, top, top, bottom, bottom);
        draw.AddRectFilledMultiColor({0, horizon}, size, near, near, ground, ground);
        draw.PushClipRect({0, 0}, {size.x, horizon});
        glow(draw, {sun, horizon}, {1000.0f * ui.scale, 470.0f * ui.scale}, {0.93f, 0.56f, 0.40f, 0.25f + 0.40f * fraction});
        glow(draw, {sun, horizon}, {260.0f * ui.scale, 150.0f * ui.scale}, {1.0f, 0.78f, 0.58f, 0.25f + 0.45f * fraction});
        draw.PopClipRect();

        const ImU32 light = ImGui::GetColorU32(ImVec4(1.0f, 0.88f, 0.74f, 1.0f));
        draw.AddLine({left, horizon}, {right, horizon}, ImGui::GetColorU32(Palette::LINE), ui.scale);
        draw.AddLine({left, horizon}, {sun, horizon}, light, 2.0f * ui.scale);

        const auto write = [&](const ImVec2 at, const bool rightAligned, const float height, const ImVec4 &color, const char *text) {
            const float pixels = height * ui.scale;
            const float width = ui.fonts.regular->CalcTextSizeA(pixels, FLT_MAX, 0.0f, text).x;
            draw.AddText(ui.fonts.regular, pixels, {rightAligned ? at.x - width : at.x, at.y}, ImGui::GetColorU32(color), text);
            return width;
        };
        char text[64];
        std::snprintf(text, sizeof text, "%u", static_cast<uint32_t>(fraction * 100.0f));
        const float number = write({left, horizon + 32.0f * ui.scale}, false, FontSize::NUMBER, Palette::TEXT, text);
        write({left + number + 8.0f * ui.scale, horizon + 68.0f * ui.scale}, false, FontSize::ITEM, Palette::TEXT_DIM, "%");

        const LoadingStage &stage = currentStage(stages);
        write({right, horizon + 48.0f * ui.scale}, true, FontSize::ITEM, Palette::TEXT, Localization::get(stage.name));
        if (stage.total > 0) {
            std::snprintf(text, sizeof text, "%u / %u", stage.finished, stage.total);
            write({right, horizon + 82.0f * ui.scale}, true, FontSize::SMALL, Palette::TEXT_DIM, text);
        }
        ImGui::PopStyleVar();
    }
} // namespace merutilm::biome::ui
