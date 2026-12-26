//
// Created by Claude Opus 5.6 on 2026-12-26.
//

#pragma once
#include <cstdint>
#include "UiTheme.hpp"

namespace merutilm::biome::ui {

    /** Covers the whole window: a progress bar and the number of the pipelines done. */
    void drawLoadingScreen(uint32_t finished, uint32_t total, const UiFonts &fonts, float uiScale);
} // namespace merutilm::biome::ui
