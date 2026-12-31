//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <cstddef>
#include <cstdint>

namespace merutilm::biome {

    /**
     * Computes a layer that no scan is used for (MaterialLayer: BARK, the leaf cards and atlases, SALT, MOSS, BIRCH_BARK) as size * size RGBA8
     * texels of both arrays, laid out as in MaterialSet. Bark and ground tile seamlessly, leaf layers are single cards
     * (alpha tested, clamp-safe border).
     */
    void bakeMaterial(uint32_t layer, uint32_t size, std::byte *albedo, std::byte *surface);

    /**
     * Draws the ripples of the wind into a scan of sand (texels as in bakeMaterial) and flattens what was trodden into it.
     * Dry grains hardly shine, the scan was taken of damp ones.
     */
    void rippleSand(uint32_t size, std::byte *albedo, std::byte *surface);

    /**
     * The ground of the volcanoes: bare lava with pockets full of cinders. albedo, surface: at first the scan of the lava, then
     * the mixture; gravel, gravelSurface: the scan of the stones, which are laid twice across the picture.
     */
    void mixCinders(uint32_t size, std::byte *albedo, std::byte *surface, const std::byte *gravel, const std::byte *gravelSurface);
} // namespace merutilm::biome
