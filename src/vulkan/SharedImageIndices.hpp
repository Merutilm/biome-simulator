//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <cstdint>

namespace merutilm::biome::SharedImageIndices {
    static constexpr uint32_t MF_SCENE_COLOR = 0;
    static constexpr uint32_t MF_SCENE_DEPTH = 1; // sampled by the light shaft pass
    static constexpr uint32_t MF_VOLUMETRIC = 2;  // quarter resolution: in-scattering rgb, transmittance a
    // bloom pyramid: downsamples 1/2 .. 1/32 and upsample sums 1/2 .. 1/16 (BLOOM_UP_1 = final bloom)
    static constexpr uint32_t MF_BLOOM_DOWN_1 = 3; // + level - 1, levels 1 .. 5
    static constexpr uint32_t MF_BLOOM_UP_1 = 8;   // + level - 1, levels 1 .. 4
    static constexpr uint32_t BLOOM_LEVELS = 5;
    // TAA output (internal resolution): frame i writes image i and reads image 1 - i as history
    static constexpr uint32_t MF_TAA = 12;
    static constexpr uint32_t MF_CLOUDS = 13; // quarter resolution: rgb in-scattering, a transmittance

    // internal resolution, rg16f: how fast the wind moves the plant in a pixel over the picture (UV per s)
    static constexpr uint32_t MF_FLOW = 14;

    // DLSS only (created when DLSS is active, so they come last): internal resolution composite colour (rgba16f),
    // motion (rg16f, UV)
    static constexpr uint32_t MF_DLSS_COLOR = 15;
    static constexpr uint32_t MF_DLSS_MOTION = 16;
} // namespace merutilm::biome::SharedImageIndices
