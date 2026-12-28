//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace merutilm::biome {

    /**
     * All surface materials (MaterialLayer) as two arrays of square BC7 pictures with their mip levels:
     *   albedo (sRGB):   rgb albedo, a height (ground, rock, bark) or coverage (leaf cards)
     *   surface (unorm): rg tangent normal xy (0.5 + 0.5 n), b roughness, a ambient occlusion
     * One level after another, the largest first, each with all layers in a row.
     */
    struct MaterialSet {
        uint32_t size = 0;
        uint32_t layers = 0;
        uint32_t levels = 0;
        std::vector<std::byte> albedo, surface;

        /** Empty pictures. size: texels of a side, a power of two. */
        MaterialSet(uint32_t size, uint32_t layers);

        /** Position of a layer of a level in albedo and surface (bytes). */
        [[nodiscard]] size_t offsetOf(uint32_t level, uint32_t layer) const;

        /** Writes the file that load reads; the build does it (tools/material_pack). */
        void save(const std::filesystem::path &path) const;

        static MaterialSet load(const std::filesystem::path &path);
    };
} // namespace merutilm::biome
