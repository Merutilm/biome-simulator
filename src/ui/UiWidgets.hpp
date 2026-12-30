//
// Created by Claude Opus 5.6 on 2026-12-27.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include "../localization/TextKey.hpp"
#include "UiTheme.hpp"

/**
 * Thin lines and text instead of filled boxes. All of them fill the width of the content region. They take the key of a text
 * and look it up themselves (Localization).
 */
namespace merutilm::biome::ui {

    struct SliderOptions {
        bool logarithmic = false;

        // shown in place of the value 0, e.g. "off"
        std::optional<TextKey> zeroText = std::nullopt;
    };

    /**
     * The name, the value at the right end and a thin line with a dot below. True when the value changed.
     * number: printf format of the number alone; text: what stands around it, with { $value }.
     */
    bool slider(const UiContext &ui, TextKey label, float &value, float min, float max, const char *number, TextKey text,
                SliderOptions options = {});

    /** The name and a switch at the right end. True when it changed. */
    bool toggle(const UiContext &ui, TextKey label, bool &value);

    /** Text that is underlined under the mouse. True when it was clicked. */
    bool textButton(const UiContext &ui, TextKey label, bool accent = false);

    /** One of the names, which stand side by side below the label (if there is one). True when it changed. */
    bool choice(const UiContext &ui, std::optional<TextKey> label, std::span<const TextKey> names, uint32_t &index);

    /** The name and a value that cannot be changed here. */
    void valueRow(const UiContext &ui, TextKey label, const std::string &value);

    void heading(const UiContext &ui, TextKey text);

    void hint(TextKey text);

    /** For a text whose places are filled in: Localization::format. */
    void hint(const std::string &text);

    /** Height of the sun over the day; the sun (the moon at night) can be dragged along it. True when the hour changed. */
    bool sunCurve(const UiContext &ui, float &hour);

    /** Eight shapes of the moon: a click takes one of them, dragging also what lies between. True when it changed. */
    bool moonPicker(const UiContext &ui, float &moonAge);

    /** An ellipse that fades out toward its edge. */
    void glow(ImDrawList &draw, ImVec2 centre, ImVec2 radius, const ImVec4 &color);
} // namespace merutilm::biome::ui
