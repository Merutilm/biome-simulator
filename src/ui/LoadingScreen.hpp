//
// Created by Claude Opus 5.6 on 2026-12-26.
//

#pragma once
#include <cstdint>
#include <span>
#include "UiTheme.hpp"

namespace merutilm::biome::ui {

    /** One line of the loading screen. */
    struct LoadingStage {
        const char *name;
        uint32_t finished;
        uint32_t total; // 0: not known yet, nothing is done
        float share;    // of the whole loading; the shares of all stages add up to 1
    };

    /** Share of the loading that is done, 0 .. 1. */
    float loadingFraction(std::span<const LoadingStage> stages);

    /** Covers the whole window: the percentage, a progress bar (both from fraction) and how far each stage is. */
    void drawLoadingScreen(float fraction, std::span<const LoadingStage> stages, const UiFonts &fonts, float uiScale);
} // namespace merutilm::biome::ui
