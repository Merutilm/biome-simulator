//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
//

#pragma once
#include <cstddef>
#include <cstdint>

namespace merutilm::biome {

    /**
     * Computes a layer that no scan is used for (MaterialLayer: BARK, the leaf cards, SALT, MOSS, BIRCH_BARK) as size * size RGBA8
     * texels of both arrays, laid out as in MaterialSet. Bark and ground tile seamlessly, leaf layers are single cards
     * (alpha tested, clamp-safe border).
     */
    void bakeMaterial(uint32_t layer, uint32_t size, std::byte *albedo, std::byte *surface);

} // namespace merutilm::biome
