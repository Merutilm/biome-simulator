//
// Created by Claude Opus 5.6 on 2026-12-27.
//

#pragma once
#include <span>
#include "UiTheme.hpp"

/** Thin lines and text instead of filled boxes. All of them fill the width of the content region. */
namespace merutilm::biome::ui {

    struct SliderOptions {
        bool logarithmic = false;

        // shown in place of the value 0, e.g. "off"
        const char *zeroText = nullptr;
    };

    /** The name, the value at the right end and a thin line with a dot below. True when the value changed. */
    bool slider(const UiContext &ui, const char *label, float &value, float min, float max, const char *format,
                SliderOptions options = {});

    /** The name and a switch at the right end. True when it changed. */
    bool toggle(const UiContext &ui, const char *label, bool &value);

    /** Text that is underlined under the mouse. True when it was clicked. */
    bool textButton(const UiContext &ui, const char *label, bool accent = false);

    /** One of the names, which stand side by side below the label (nullptr: no label). True when it changed. */
    bool choice(const UiContext &ui, const char *label, std::span<const char *const> names, int &index);

    /** The name and a value that cannot be changed here. */
    void valueRow(const UiContext &ui, const char *label, const char *value);

    void heading(const UiContext &ui, const char *text);

    void hint(const char *text);

    /** Height of the sun over the day; the sun (the moon at night) can be dragged along it. True when the hour changed. */
    bool sunCurve(const UiContext &ui, float &hour);

    /** Eight shapes of the moon: a click takes one of them, dragging also what lies between. True when it changed. */
    bool moonPicker(const UiContext &ui, float &moonAge);

    /** An ellipse that fades out toward its edge. */
    void glow(ImDrawList &draw, ImVec2 centre, ImVec2 radius, const ImVec4 &color);
} // namespace merutilm::biome::ui
