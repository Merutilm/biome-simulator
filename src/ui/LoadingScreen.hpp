//
// Created by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <cstdint>
#include <span>
#include "../localization/TextKey.hpp"
#include "UiTheme.hpp"

namespace merutilm::biome::ui {

    /** One line of the loading screen. */
    struct LoadingStage {
        TextKey name;
        uint32_t finished;

        // 0: not known yet, nothing is done
        uint32_t total;

        // of the whole loading; the shares of all stages add up to 1
        float share;
    };

    /** Share of the loading that is done, 0 .. 1. */
    float loadingFraction(std::span<const LoadingStage> stages);

    /** The first stage that is not done yet; the last one when all are. */
    const LoadingStage &currentStage(std::span<const LoadingStage> stages);

    /**
     * Covers the whole window with a morning: the sun moves along the horizon and the sky brightens with the fraction. Below
     * stand the percentage and the current stage. With opacity < 1 the landscape shows through.
     */
    void drawLoadingScreen(const UiContext &ui, float fraction, std::span<const LoadingStage> stages, float opacity);
} // namespace merutilm::biome::ui
