//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>

namespace merutilm::biome {

    /** Name of the scan in materials/ that a layer shows; nullptr: the layer is computed (bakeMaterial). */
    const char *scannedMaterialName(uint32_t layer);

    /**
     * Reads a scan into the two texels of a layer (MaterialSet), size * size * 4 bytes each. v points up in the picture;
     * the heights are stretched to 0 .. 1, because the scans use only a part of the range. The pictures must be size
     * texels wide and as high or a multiple of it (then squeezed).
     */
    void loadScannedMaterial(const std::filesystem::path &directory, const char *name, uint32_t size, std::byte *albedo,
                             std::byte *surface);

} // namespace merutilm::biome
