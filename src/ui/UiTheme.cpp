//
// Created by Claude Opus 5.5 on 2026-12-22.
//

#include "UiTheme.hpp"

#include <filesystem>
#include <vulkan-helper/base/exception.hpp>
#include <vulkan-helper/util/ExecutableUtils.hpp>

namespace merutilm::biome::ui {

    UiFonts setupUi(const float uiScale) {
        ImGuiIO &io = ImGui::GetIO();
        io.IniFilename = nullptr; // no imgui.ini next to the executable

        const std::filesystem::path dir = vkh::ExecutableUtils::getExecutableDirectory() / ".." / "res" / "fonts";
        const std::filesystem::path regularPath = dir / "Pretendard-Regular.otf";
        const std::filesystem::path semiBoldPath = dir / "Pretendard-SemiBold.otf";
        if (!std::filesystem::exists(regularPath) || !std::filesystem::exists(semiBoldPath)) {
            throw vkh::exception_init("Pretendard fonts not found in " + dir.string());
        }

        UiFonts fonts;
        fonts.regular = io.Fonts->AddFontFromFileTTF(regularPath.string().c_str(), FontSize::BODY);
        fonts.semiBold = io.Fonts->AddFontFromFileTTF(semiBoldPath.string().c_str(), FontSize::BODY);
        io.FontDefault = fonts.regular;

        ImGuiStyle &style = ImGui::GetStyle();
        style = ImGuiStyle();
        style.FontSizeBase = FontSize::BODY;
        style.FontScaleMain = uiScale;

        style.WindowPadding = {32, 28};
        style.FramePadding = {14, 9};
        style.ItemSpacing = {14, 12};
        style.ItemInnerSpacing = {10, 8};
        style.WindowRounding = 16;
        style.ChildRounding = 12;
        style.FrameRounding = 9;
        style.GrabRounding = 9;
        style.PopupRounding = 10;
        style.TabRounding = 9;
        style.WindowBorderSize = 1;
        style.FrameBorderSize = 0;
        style.GrabMinSize = 18;
        style.ScrollbarSize = 12;
        style.ScaleAllSizes(uiScale);

        ImVec4 *c = style.Colors;
        c[ImGuiCol_Text] = Palette::TEXT;
        c[ImGuiCol_TextDisabled] = Palette::TEXT_DIM;
        c[ImGuiCol_WindowBg] = Palette::PANEL;
        c[ImGuiCol_ChildBg] = {0, 0, 0, 0};
        c[ImGuiCol_PopupBg] = Palette::PANEL_SOFT;
        c[ImGuiCol_Border] = Palette::LINE;
        c[ImGuiCol_Separator] = Palette::LINE;
        c[ImGuiCol_FrameBg] = Palette::PANEL_SOFT;
        c[ImGuiCol_FrameBgHovered] = {0.14f, 0.15f, 0.18f, 1.0f};
        c[ImGuiCol_FrameBgActive] = {0.16f, 0.17f, 0.21f, 1.0f};
        c[ImGuiCol_SliderGrab] = Palette::ACCENT;
        c[ImGuiCol_SliderGrabActive] = {0.50f, 0.68f, 1.0f, 1.0f};
        c[ImGuiCol_CheckMark] = Palette::ACCENT;
        c[ImGuiCol_Button] = Palette::PANEL_SOFT;
        c[ImGuiCol_ButtonHovered] = {0.15f, 0.16f, 0.20f, 1.0f};
        c[ImGuiCol_ButtonActive] = {0.18f, 0.20f, 0.25f, 1.0f};
        c[ImGuiCol_Header] = Palette::ACCENT_SOFT;
        c[ImGuiCol_HeaderHovered] = {0.36f, 0.58f, 1.0f, 0.12f};
        c[ImGuiCol_HeaderActive] = {0.36f, 0.58f, 1.0f, 0.24f};
        c[ImGuiCol_ModalWindowDimBg] = {0, 0, 0, 0.45f};
        return fonts;
    }
} // namespace merutilm::biome::ui
