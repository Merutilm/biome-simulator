//
// Created by Claude Opus 5.6 on 2026-12-26.
//

#include "MapScreen.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include "../terrain/Climate.hpp"

namespace merutilm::biome::ui {

    namespace {
        constexpr double MIN_METRES_PER_PIXEL = 0.5;
        constexpr double MAX_METRES_PER_PIXEL = 1000.0;
        constexpr float CLICK_DISTANCE = 5.0f; // pixels: farther is a drag

        /** Text on a dark rounded plate; anchor: which point of the plate lies at `at` (0 .. 1). */
        void label(ImDrawList &draw, const ImVec2 at, const ImVec2 anchor, const char *text, const UiFonts &fonts,
                   const float uiScale) {
            const float fontSize = FontSize::BODY * uiScale;
            const ImVec2 size = fonts.regular->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, text);
            const ImVec2 pad = {12.0f * uiScale, 7.0f * uiScale};
            const ImVec2 corner = {at.x - anchor.x * (size.x + 2 * pad.x), at.y - anchor.y * (size.y + 2 * pad.y)};
            draw.AddRectFilled(corner, {corner.x + size.x + 2 * pad.x, corner.y + size.y + 2 * pad.y},
                               ImGui::GetColorU32(ImVec4(0.067f, 0.075f, 0.094f, 0.80f)), 6.0f * uiScale);
            draw.AddText(fonts.regular, fontSize, {corner.x + pad.x, corner.y + pad.y}, ImGui::GetColorU32(Palette::TEXT), text);
        }

        /** Bar of a round length (1, 2 or 5 times a power of ten) in the lower left corner. */
        void scaleBar(ImDrawList &draw, const ImVec2 size, const double metresPerPixel, const UiFonts &fonts,
                      const float uiScale) {
            const double longest = 240.0 * uiScale * metresPerPixel;
            const double power = std::pow(10.0, std::floor(std::log10(longest)));
            const double length = power * (longest >= 5 * power ? 5.0 : longest >= 2 * power ? 2.0 : 1.0);
            const float margin = 24.0f * uiScale, y = size.y - margin;
            const auto width = static_cast<float>(length / metresPerPixel);
            draw.AddRectFilled({margin - 1, y - 5 * uiScale}, {margin + width + 1, y + uiScale}, IM_COL32(0, 0, 0, 160));
            draw.AddRectFilled({margin, y - 4 * uiScale}, {margin + width, y}, ImGui::GetColorU32(Palette::TEXT));
            char text[32];
            if (length >= 1000) std::snprintf(text, sizeof text, "%.0f km", length / 1000);
            else std::snprintf(text, sizeof text, "%.0f m", length);
            label(draw, {margin, y - 12 * uiScale}, {0, 1}, text, fonts, uiScale);
        }

        void cameraArrow(ImDrawList &draw, const ImVec2 at, const float yaw, const float uiScale) {
            const ImVec2 f = {std::sin(yaw), std::cos(yaw)}, r = {-f.y, f.x};
            const auto point = [&](const float forward, const float right) {
                return ImVec2(at.x + (f.x * forward + r.x * right) * uiScale, at.y + (f.y * forward + r.y * right) * uiScale);
            };
            const ImVec2 tip = point(17, 0), left = point(-11, -10), back = point(-5, 0), rightEnd = point(-11, 10);
            for (const bool rim: {true, false}) {
                const ImU32 color = rim ? IM_COL32(0, 0, 0, 200) : IM_COL32(255, 88, 64, 255);
                if (rim) {
                    draw.AddQuad(tip, left, back, rightEnd, color, 4.0f * uiScale);
                } else {
                    draw.AddTriangleFilled(tip, left, back, color);
                    draw.AddTriangleFilled(tip, back, rightEnd, color);
                }
            }
        }
    } // namespace

    MapActions drawMapScreen(const MapView &view, const MapStatus &status, const UiFonts &fonts, const float uiScale) {
        const ImGuiIO &io = ImGui::GetIO();
        const ImVec2 size = io.DisplaySize;
        ImDrawList &draw = *ImGui::GetBackgroundDrawList();
        draw.AddImage(reinterpret_cast<ImTextureID>(status.picture), {0, 0}, size, {0, 0}, {status.usedPart.x, status.usedPart.y});

        const glm::dvec2 middle = glm::dvec2(size.x, size.y) * 0.5;
        const auto toWorld = [&](const ImVec2 p) { return view.centre + (glm::dvec2(p.x, p.y) - middle) * view.metresPerPixel; };
        const glm::dvec2 camera = (status.position - view.centre) / view.metresPerPixel + middle;
        cameraArrow(draw, {static_cast<float>(camera.x), static_cast<float>(camera.y)}, status.yaw, uiScale);
        scaleBar(draw, size, view.metresPerPixel, fonts, uiScale);
        const float margin = 24.0f * uiScale;
        label(draw, {size.x * 0.5f, size.y - margin}, {0.5f, 1},
              status.clickTeleports ? "끌기: 이동   휠: 확대·축소   클릭: 순간이동   M: 닫기" : "끌기: 이동   휠: 확대·축소   M: 닫기",
              fonts, uiScale);

        MapActions actions = {.view = view, .teleport = std::nullopt};
        if (io.WantCaptureMouse || !ImGui::IsMousePosValid()) return actions;

        const glm::dvec2 place = toWorld(io.MousePos);
        const auto x = static_cast<float>(place.x), z = static_cast<float>(place.y);
        const float height = calc::surface_height(x, z, status.seed);
        const BiomeSample biome = climate::sample({x, z}, height, 1.0f, status.seed);
        char text[128];
        std::snprintf(text, sizeof text, "%s   %s %.0f m   (%.0f, %.0f)", BIOME_NAMES_KO[static_cast<size_t>(biome.primary)],
                      height < 0 ? "수심" : "높이", std::abs(height), place.x, place.y);
        label(draw, {size.x - margin, size.y - margin}, {1, 1}, text, fonts, uiScale);

        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left, CLICK_DISTANCE)) {
            actions.view.centre -= glm::dvec2(io.MouseDelta.x, io.MouseDelta.y) * view.metresPerPixel;
        }
        if (io.MouseWheel != 0.0f) { // the place under the cursor stays there
            actions.view.metresPerPixel = std::clamp(view.metresPerPixel * std::pow(0.8, static_cast<double>(io.MouseWheel)),
                                                     MIN_METRES_PER_PIXEL, MAX_METRES_PER_PIXEL);
            actions.view.centre = place + (view.centre - place) * (actions.view.metresPerPixel / view.metresPerPixel);
        }
        const bool clicked = ImGui::IsMouseReleased(ImGuiMouseButton_Left) &&
                             io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < CLICK_DISTANCE * CLICK_DISTANCE;
        if (clicked && status.clickTeleports) actions.teleport = place;
        return actions;
    }
} // namespace merutilm::biome::ui
