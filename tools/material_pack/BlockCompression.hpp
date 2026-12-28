//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <cstddef>
#include <cstdint>

namespace merutilm::biome {

    /** Channel of a BC7 block that may get end points and weights of its own (rotation of mode 5). */
    enum class LoneChannel : uint8_t { ALPHA = 0, RED = 1, GREEN = 2, BLUE = 3 };

    /**
     * BC7 of an RGBA8 image, 16 bytes per 4 x 4 texels, row after row; the rim is repeated where a side is no multiple
     * of 4. Each block takes the better one of two modes: all four channels on one line with 16 steps (mode 6), or the
     * lone channel by itself with 4 steps each (mode 5).
     */
    void compressBc7(const std::byte *rgba, uint32_t width, uint32_t height, LoneChannel lone, std::byte *blocks);

    /** Bytes of the BC7 blocks of an image. */
    constexpr size_t bc7Size(const uint32_t width, const uint32_t height) {
        return static_cast<size_t>((width + 3) / 4) * ((height + 3) / 4) * 16;
    }
} // namespace merutilm::biome
