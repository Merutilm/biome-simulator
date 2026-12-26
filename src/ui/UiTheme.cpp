//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-27.
//

#include "UiTheme.hpp"

#include <filesystem>
#include <glm/glm.hpp>
#include <vulkan-helper/base/exception.hpp>
#include <vulkan-helper/util/ExecutableUtils.hpp>

namespace merutilm::biome::ui {

    namespace {
        constexpr Theme SUNRISE = {.accent = {1.0f, 0.784f, 0.667f, 1.0f}, .shade = {0.165f, 0.110f, 0.110f, 1.0f}};
        constexpr Theme NOON = {.accent = {0.980f, 0.886f, 0.667f, 1.0f}, .shade = {0.102f, 0.110f, 0.118f, 1.0f}};
        constexpr Theme DUSK = {.accent = {1.0f, 0.745f, 0.478f, 1.0f}, .shade = {0.157f, 0.102f, 0.071f, 1.0f}};
        constexpr Theme NIGHT = {.accent = {0.690f, 0.784f, 0.941f, 1.0f}, .shade = {0.039f, 0.055f, 0.110f, 1.0f}};

        ImVec4 mix(const ImVec4 &a, const ImVec4 &b, const float t) {
            return {glm::mix(a.x, b.x, t), glm::mix(a.y, b.y, t), glm::mix(a.z, b.z, t), glm::mix(a.w, b.w, t)};
        }

        Theme mix(const Theme &a, const Theme &b, const float t) {
            return {.accent = mix(a.accent, b.accent, t), .shade = mix(a.shade, b.shade, t)};
        }

        ImVec4 withAlpha(const ImVec4 &color, const float alpha) { return {color.x, color.y, color.z, alpha}; }
    } // namespace

    UiFonts loadFonts() {
        ImGuiIO &io = ImGui::GetIO();

        // no imgui.ini next to the executable
        io.IniFilename = nullptr;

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
        return fonts;
    }

    void applyStyle(const UiContext &ui) {
        ImGuiStyle &style = ImGui::GetStyle();
        style = ImGuiStyle();
        style.FontSizeBase = FontSize::BODY;
        style.FontScaleMain = ui.scale;

        style.FramePadding = {12, 7};
        style.ItemSpacing = {14, 12};
        style.ItemInnerSpacing = {8, 8};
        style.FrameRounding = 3;
        style.PopupRounding = 3;
        style.WindowBorderSize = 0;
        style.ChildBorderSize = 0;
        style.FrameBorderSize = 0;
        style.ScrollbarSize = 8;
        style.ScrollbarRounding = 4;
        style.ScaleAllSizes(ui.scale);

        ImVec4 *c = style.Colors;
        c[ImGuiCol_Text] = Palette::TEXT;
        c[ImGuiCol_TextDisabled] = Palette::TEXT_DIM;
        c[ImGuiCol_TextSelectedBg] = withAlpha(ui.theme.accent, 0.35f);
        c[ImGuiCol_InputTextCursor] = Palette::TEXT;
        c[ImGuiCol_WindowBg] = {0, 0, 0, 0};
        c[ImGuiCol_ChildBg] = {0, 0, 0, 0};
        c[ImGuiCol_PopupBg] = withAlpha(ui.theme.shade, 0.95f);
        c[ImGuiCol_Border] = Palette::LINE;
        c[ImGuiCol_FrameBg] = withAlpha(Palette::TEXT, 0.08f);
        c[ImGuiCol_FrameBgHovered] = withAlpha(Palette::TEXT, 0.12f);
        c[ImGuiCol_FrameBgActive] = withAlpha(Palette::TEXT, 0.16f);
        c[ImGuiCol_Button] = withAlpha(Palette::TEXT, 0.08f);
        c[ImGuiCol_ButtonHovered] = withAlpha(Palette::TEXT, 0.16f);
        c[ImGuiCol_ButtonActive] = withAlpha(Palette::TEXT, 0.24f);
        c[ImGuiCol_ScrollbarBg] = {0, 0, 0, 0};
        c[ImGuiCol_ScrollbarGrab] = withAlpha(Palette::TEXT, 0.20f);
        c[ImGuiCol_ScrollbarGrabHovered] = withAlpha(Palette::TEXT, 0.35f);
        c[ImGuiCol_ScrollbarGrabActive] = withAlpha(Palette::TEXT, 0.50f);
        c[ImGuiCol_NavCursor] = ui.theme.accent;
    }

    Theme themeAt(const float sunHeight, const bool morning) {
        const Theme low = mix(NIGHT, morning ? SUNRISE : DUSK, glm::smoothstep(-0.18f, 0.0f, sunHeight));
        return mix(low, NOON, glm::smoothstep(0.12f, 0.5f, sunHeight));
    }
} // namespace merutilm::biome::ui
