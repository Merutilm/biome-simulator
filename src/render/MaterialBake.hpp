//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-27.
//

#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace merutilm::biome {

    /**
     * Procedural surface material set (stand-in for scanned PBR sets: same layout, swappable later).
     * Two 2D array textures with the same layer order:
     *   albedo array (RGBA8 sRGB):  rgb albedo, a height (ground / rock / bark) or coverage (leaf cards)
     *   surface array (RGBA8 unorm): rg tangent normal xy (0.5 + 0.5 n), b roughness, a ambient occlusion
     * Ground / rock / bark layers tile seamlessly; leaf layers are single cards (alpha tested, clamp-safe border).
     * Layer indices must equal MAT_* in shaders/include/materials.glsl.
     */
    namespace MaterialLayer {
        constexpr uint32_t ROCK = 0;
        constexpr uint32_t SOIL = 1;
        constexpr uint32_t GRASS_GROUND = 2;
        constexpr uint32_t SAND = 3;
        constexpr uint32_t SNOW = 4;
        constexpr uint32_t LITTER = 5;
        constexpr uint32_t BARK = 6;
        constexpr uint32_t LEAF_BROAD = 7;
        constexpr uint32_t LEAF_SMALL = 8;
        constexpr uint32_t NEEDLES = 9;
        constexpr uint32_t SALT = 10;
        constexpr uint32_t LAVA_ROCK = 11;
        constexpr uint32_t MOSS = 12;
        constexpr uint32_t GRAVEL = 13;
        constexpr uint32_t CRACKED = 14;
        constexpr uint32_t COUNT = 15;
    } // namespace MaterialLayer

    struct MaterialBake {
        uint32_t size = 0;
        uint32_t layers = 0;
        std::vector<std::byte> albedo;  // size * size * layers * 4
        std::vector<std::byte> surface; // size * size * layers * 4
    };

    /** CPU bake of every layer (threaded, deterministic). */
    MaterialBake bakeMaterials(uint32_t size);

} // namespace merutilm::biome
