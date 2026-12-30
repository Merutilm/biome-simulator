//
// Created by Claude Opus 5.6 on 2026-12-27.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "UiWidgets.hpp"
#include "../localization/Localization.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <imgui_internal.h>
#include <numbers>

namespace merutilm::biome::ui {

    namespace {
        constexpr float PI = std::numbers::pi_v<float>;

        // lowest height of everything that can be clicked, at 1080 lines
        constexpr float TOUCH_HEIGHT = 32.0f;

        ImU32 colorOf(const ImVec4 &color, const float alpha = 1.0f) {
            return ImGui::GetColorU32(ImVec4(color.x, color.y, color.z, color.w * alpha));
        }

        /** The name at the left and a value at the right end of a line, without an item of ImGui. */
        void drawRow(const ImVec2 at, const float width, const float height, const TextKey label, const char *value) {
            ImDrawList &draw = *ImGui::GetWindowDrawList();
            ImGui::PushFont(nullptr, FontSize::ITEM);
            draw.AddText({at.x, at.y + (height - ImGui::GetFontSize()) * 0.5f}, colorOf(Palette::TEXT), Localization::get(label));
            ImGui::PopFont();
            ImGui::PushFont(nullptr, FontSize::SMALL);
            const float valueWidth = ImGui::CalcTextSize(value).x;
            draw.AddText({at.x + width - valueWidth, at.y + (height - ImGui::GetFontSize()) * 0.5f}, colorOf(Palette::TEXT_DIM), value);
            ImGui::PopFont();
        }

        /** For the ids of ImGui: they do not depend on the language. */
        int32_t idOf(const TextKey key) { return static_cast<int32_t>(key); }

        /** Position of the value on the line, 0 .. 1. */
        float shareOf(const float value, const float min, const float max, const bool logarithmic) {
            const float share = logarithmic ? std::log(value / min) / std::log(max / min) : (value - min) / (max - min);
            return std::clamp(share, 0.0f, 1.0f);
        }

        /** The lit part of the moon at the age 0 .. 1; it grows from the right. */
        void drawMoon(ImDrawList &draw, const ImVec2 centre, const float radius, const float age, const ImU32 color) {
            constexpr int32_t STEPS = 16;
            const float side = age <= 0.5f ? 1.0f : -1.0f;
            const float inner = std::cos(2.0f * PI * age);
            draw.AddCircle(centre, radius, colorOf(Palette::TEXT, 0.35f));

            // the sign keeps the path clockwise on both sides
            const auto angle = [side](const int32_t i) { return side * PI * (static_cast<float>(i) / STEPS - 0.5f); };

            // nothing is lit at the new moon
            if (age < 0.02f || age > 0.98f) return;
            for (int32_t i = 0; i <= STEPS; ++i) {
                const float a = angle(i);
                draw.PathLineTo({centre.x + side * radius * std::cos(a), centre.y + radius * std::sin(a)});
            }
            for (int32_t i = STEPS - 1; i > 0; --i) {
                const float a = angle(i);
                draw.PathLineTo({centre.x + side * inner * radius * std::cos(a), centre.y + radius * std::sin(a)});
            }
            draw.PathFillConcave(color);
        }
    } // namespace

    bool slider(const UiContext &ui, const TextKey label, float &value, const float min, const float max, const char *number,
                const TextKey text, const SliderOptions options) {
        char digits[64];
        std::snprintf(digits, sizeof digits, number, value);
        const bool zero = options.zeroText.has_value() && value <= 0.0f;
        const std::string shown = zero ? Localization::get(*options.zeroText) : Localization::format(text, {{"value", digits}});
        const float width = ImGui::GetContentRegionAvail().x;
        const float height = TOUCH_HEIGHT * ui.scale;
        ImGui::PushID(idOf(label));
        ImGui::BeginGroup();
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        drawRow(ImGui::GetCursorScreenPos(), width, height, label, shown.c_str());
        ImGui::Dummy({width, height});

        // ImGui's own slider does the work (scale, Ctrl + click, keyboard) but is not seen unless a number is typed into it
        const bool typing = ImGui::TempInputIsActive(ImGui::GetID("##value"));
        const ImVec4 hidden = {0, 0, 0, 0};
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0, std::max(height * 0.75f - ImGui::GetFontSize(), 0.0f) * 0.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 1.0f);
        for (const ImGuiCol c: {ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive}) ImGui::PushStyleColor(c, hidden);
        if (!typing) {
            for (const ImGuiCol c: {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_Text}) {
                ImGui::PushStyleColor(c, hidden);
            }
        }
        ImGui::SetNextItemWidth(width);
        const bool changed = ImGui::SliderFloat("##value", &value, min, max, number,
                                                ImGuiSliderFlags_AlwaysClamp | (options.logarithmic ? ImGuiSliderFlags_Logarithmic : 0));
        ImGui::PopStyleColor(typing ? 2 : 6);
        ImGui::PopStyleVar(2);

        if (!typing) {
            const bool held = ImGui::IsItemHovered() || ImGui::IsItemActive();
            const ImVec2 corner = ImGui::GetItemRectMin();
            const float y = corner.y + ImGui::GetItemRectSize().y * 0.5f;
            const float x = corner.x + width * shareOf(value, min, max, options.logarithmic);
            const float thickness = 2.0f * ui.scale;
            ImDrawList &draw = *ImGui::GetWindowDrawList();
            draw.AddLine({corner.x, y}, {corner.x + width, y}, colorOf(Palette::LINE), thickness);
            draw.AddLine({corner.x, y}, {x, y}, colorOf(ui.theme.accent), thickness);
            draw.AddCircleFilled({x, y}, (held ? 9.0f : 7.0f) * ui.scale, colorOf(Palette::TEXT));
        }
        ImGui::PopStyleVar();
        ImGui::EndGroup();
        ImGui::PopID();
        return changed;
    }

    bool toggle(const UiContext &ui, const TextKey label, bool &value) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        const float height = TOUCH_HEIGHT * ui.scale;
        ImGui::PushID(idOf(label));
        const bool clicked = ImGui::InvisibleButton("##toggle", {width, height});
        ImGui::PopID();
        if (clicked) value = !value;
        drawRow(at, width, height, label, "");

        const ImVec2 size = {46.0f * ui.scale, 24.0f * ui.scale};
        const ImVec2 corner = {at.x + width - size.x, at.y + (height - size.y) * 0.5f};
        const ImVec2 end = {corner.x + size.x, corner.y + size.y};
        const float radius = size.y * 0.5f;
        const float knob = radius - 3.0f * ui.scale;
        const float hovered = ImGui::IsItemHovered() ? 1.0f : 0.85f;
        ImDrawList &draw = *ImGui::GetWindowDrawList();
        if (value) {
            draw.AddRectFilled(corner, end, colorOf(ui.theme.accent, hovered), radius);
            draw.AddCircleFilled({end.x - radius, corner.y + radius}, knob, colorOf(ui.theme.shade));
        } else {
            draw.AddRect(corner, end, colorOf(Palette::TEXT_DIM, hovered), radius, 0, 1.5f * ui.scale);
            draw.AddCircleFilled({corner.x + radius, corner.y + radius}, knob * 0.8f, colorOf(Palette::TEXT_DIM, hovered));
        }
        return clicked;
    }

    bool textButton(const UiContext &ui, const TextKey label, const bool accent) {
        const char *name = Localization::get(label);
        ImGui::PushFont(accent ? ui.fonts.semiBold : nullptr, FontSize::ITEM);
        const ImVec2 text = ImGui::CalcTextSize(name);
        const float height = std::max(TOUCH_HEIGHT * ui.scale, text.y);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::PushID(idOf(label));
        const bool clicked = ImGui::InvisibleButton("##button", {text.x, height});
        ImGui::PopID();
        const bool hovered = ImGui::IsItemHovered();
        const ImU32 color = colorOf(accent ? ui.theme.accent : hovered ? Palette::TEXT : Palette::TEXT_DIM);
        const float y = at.y + (height - text.y) * 0.5f;
        ImDrawList &draw = *ImGui::GetWindowDrawList();
        draw.AddText({at.x, y}, color, name);
        if (hovered) draw.AddLine({at.x, y + text.y + 2 * ui.scale}, {at.x + text.x, y + text.y + 2 * ui.scale}, color, 1.5f * ui.scale);
        ImGui::PopFont();
        return clicked;
    }

    bool choice(const UiContext &ui, const std::optional<TextKey> label, const std::span<const TextKey> names, uint32_t &index) {
        const uint32_t before = index;
        ImGui::PushID(idOf(label.value_or(names.front())));
        ImGui::BeginGroup();
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(28.0f * ui.scale, 0));
        if (label.has_value()) valueRow(ui, *label, "");
        ImDrawList &draw = *ImGui::GetWindowDrawList();
        for (uint32_t i = 0; i < names.size(); ++i) {
            const char *name = Localization::get(names[i]);
            if (i > 0) ImGui::SameLine();
            const bool selected = i == index;
            ImGui::PushFont(selected ? ui.fonts.semiBold : nullptr, label.has_value() ? FontSize::BODY : FontSize::ITEM);

            // as wide as in bold: nothing moves when another one is taken
            const float width = ui.fonts.semiBold->CalcTextSizeA(ImGui::GetFontSize(), FLT_MAX, 0.0f, name).x;
            const float height = TOUCH_HEIGHT * ui.scale;
            const ImVec2 at = ImGui::GetCursorScreenPos();
            ImGui::PushID(idOf(names[i]));
            if (ImGui::InvisibleButton("##name", {width, height})) index = i;
            ImGui::PopID();
            const bool bright = selected || ImGui::IsItemHovered();
            draw.AddText({at.x, at.y + (height - ImGui::GetFontSize()) * 0.5f}, colorOf(bright ? Palette::TEXT : Palette::TEXT_DIM), name);
            if (selected) draw.AddLine({at.x, at.y + height}, {at.x + width, at.y + height}, colorOf(ui.theme.accent), 2.0f * ui.scale);
            ImGui::PopFont();
        }
        ImGui::PopStyleVar();
        ImGui::EndGroup();
        ImGui::PopID();
        return index != before;
    }

    void valueRow(const UiContext &ui, const TextKey label, const std::string &value) {
        const float width = ImGui::GetContentRegionAvail().x;
        const float height = TOUCH_HEIGHT * ui.scale;
        drawRow(ImGui::GetCursorScreenPos(), width, height, label, value.c_str());
        ImGui::Dummy({width, height});
    }

    void heading(const UiContext &ui, const TextKey text) {
        ImGui::PushFont(ui.fonts.semiBold, FontSize::SMALL);
        ImGui::TextColored(ui.theme.accent, "%s", Localization::get(text));
        ImGui::PopFont();
    }

    void hint(const TextKey text) { hint(std::string(Localization::get(text))); }

    void hint(const std::string &text) {
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::TEXT_DIM);
        ImGui::PushFont(nullptr, FontSize::SMALL);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);
        ImGui::TextUnformatted(text.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
        ImGui::PopStyleColor();
    }

    bool sunCurve(const UiContext &ui, float &hour) {
        struct Moment {
            TextKey label;
            float hour;
        };
        constexpr std::array<Moment, 4> MOMENTS = {{{TextKey::SUN_RISE, 6.0f}, {TextKey::SUN_NOON, 12.0f}, {TextKey::SUN_SET, 18.4f}, {TextKey::SUN_NIGHT, 23.0f}}};
        constexpr uint32_t STEPS = 96;
        constexpr float LAST_MINUTE = 24.0f - 1.0f / 60.0f;
        const float before = hour;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const ImVec2 size = {ImGui::GetContentRegionAvail().x, 210.0f * ui.scale};
        const float horizon = at.y + size.y * 0.5f;
        ImGui::InvisibleButton("##sun", size);
        if (ImGui::IsItemActive()) hour = std::clamp((ImGui::GetIO().MousePos.x - at.x) / size.x * 24.0f, 0.0f, LAST_MINUTE);
        const bool held = ImGui::IsItemHovered() || ImGui::IsItemActive();

        // the sun rises at 6 and sets at 18, see BiomeSimApp::sunDirection
        const auto place = [&](const float h) {
            return ImVec2(at.x + h / 24.0f * size.x, horizon - std::sin((h - 6.0f) / 12.0f * PI) * size.y * 0.42f);
        };
        ImDrawList &draw = *ImGui::GetWindowDrawList();
        draw.AddLine({at.x, horizon}, {at.x + size.x, horizon}, colorOf(Palette::LINE), ui.scale);
        for (uint32_t i = 0; i < STEPS; ++i) {
            const float h = 24.0f * static_cast<float>(i) / STEPS;
            const bool up = h >= 6.0f && h < 18.0f;
            draw.AddLine(place(h), place(h + 24.0f / STEPS), colorOf(Palette::TEXT, up ? 0.8f : 0.3f), 2.0f * ui.scale);
        }
        const ImVec2 body = place(hour);
        glow(draw, body, {34.0f * ui.scale, 34.0f * ui.scale}, ui.theme.accent);
        draw.AddCircleFilled(body, (held ? 12.0f : 10.0f) * ui.scale, colorOf(ui.theme.accent));

        const ImVec2 below = ImGui::GetCursorScreenPos();
        ImGui::PushFont(nullptr, FontSize::SMALL);
        for (const auto &[label, h]: MOMENTS) {
            const char *name = Localization::get(label);
            const float width = ImGui::CalcTextSize(name).x;
            const float height = TOUCH_HEIGHT * ui.scale;
            const float x = std::min(at.x + h / 24.0f * size.x - width * 0.5f, at.x + size.x - width);
            ImGui::SetCursorScreenPos({x, below.y});
            ImGui::PushID(idOf(label));
            if (ImGui::InvisibleButton("##moment", {width, height})) hour = h;
            ImGui::PopID();
            draw.AddText({x, below.y + (height - ImGui::GetFontSize()) * 0.5f},
                         colorOf(ImGui::IsItemHovered() ? Palette::TEXT : Palette::TEXT_DIM), name);
        }
        ImGui::PopFont();
        return hour != before;
    }

    bool moonPicker(const UiContext &ui, float &moonAge) {
        using enum TextKey;
        constexpr std::array NAMES = {MOON_NEW,  MOON_WAXING_CRESCENT, MOON_FIRST_QUARTER, MOON_WAXING_GIBBOUS,
                                      MOON_FULL, MOON_WANING_GIBBOUS,  MOON_LAST_QUARTER,  MOON_WANING_CRESCENT};
        constexpr int32_t PHASES = static_cast<int32_t>(NAMES.size());
        const float before = moonAge;
        const auto nearest = [&] { return static_cast<int32_t>(std::lround(moonAge * PHASES)) % PHASES; };
        ImGui::BeginGroup();
        valueRow(ui, MOON_PHASE, Localization::get(NAMES[nearest()]));

        const float radius = 13.0f * ui.scale;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const ImVec2 size = {ImGui::GetContentRegionAvail().x, 40.0f * ui.scale};
        const float step = (size.x - 2 * radius) / (PHASES - 1);
        ImGui::InvisibleButton("##moon", size);
        if (ImGui::IsItemActive()) {
            const float place = std::clamp((ImGui::GetIO().MousePos.x - at.x - radius) / step, 0.0f, PHASES - 1.0f);
            moonAge = (ImGui::IsMouseDragging(ImGuiMouseButton_Left) ? place : std::round(place)) / PHASES;
        }
        ImDrawList &draw = *ImGui::GetWindowDrawList();
        for (int32_t i = 0; i < PHASES; ++i) {
            const ImVec2 centre = {at.x + radius + step * static_cast<float>(i), at.y + size.y * 0.5f};
            const bool taken = i == nearest();
            drawMoon(draw, centre, radius, static_cast<float>(i) / PHASES, colorOf(taken ? ui.theme.accent : Palette::TEXT, taken ? 1.0f : 0.6f));
            if (taken) draw.AddCircle(centre, radius + 4.0f * ui.scale, colorOf(ui.theme.accent), 0, 1.5f * ui.scale);
        }
        ImGui::EndGroup();
        return moonAge != before;
    }

    void glow(ImDrawList &draw, const ImVec2 centre, const ImVec2 radius, const ImVec4 &color) {
        constexpr uint32_t RINGS = 16, SEGMENTS = 48;
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        const auto first = static_cast<ImDrawIdx>(draw._VtxCurrentIdx);
        draw.PrimReserve(RINGS * SEGMENTS * 6, (RINGS + 1) * SEGMENTS);
        for (uint32_t ring = 0; ring <= RINGS; ++ring) {
            const float r = static_cast<float>(ring) / RINGS;
            const float falloff = (1.0f - r * r) * (1.0f - r * r);
            const ImU32 ringColor = colorOf(color, falloff);
            for (uint32_t s = 0; s < SEGMENTS; ++s) {
                const float a = 2.0f * PI * static_cast<float>(s) / SEGMENTS;
                draw.PrimWriteVtx({centre.x + std::cos(a) * r * radius.x, centre.y + std::sin(a) * r * radius.y}, uv, ringColor);
            }
        }
        for (uint32_t ring = 0; ring < RINGS; ++ring) {
            for (uint32_t s = 0; s < SEGMENTS; ++s) {
                const uint32_t next = (s + 1) % SEGMENTS;
                const uint32_t a = ring * SEGMENTS + s, b = ring * SEGMENTS + next;
                for (const uint32_t v: {a, b, b + SEGMENTS, a, b + SEGMENTS, a + SEGMENTS}) draw.PrimWriteIdx(static_cast<ImDrawIdx>(first + v));
            }
        }
    }
} // namespace merutilm::biome::ui
