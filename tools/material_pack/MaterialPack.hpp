//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <cstdint>
#include <filesystem>
#include "render/MaterialSet.hpp"

namespace merutilm::biome {

    /** Reads or computes every layer and compresses it, on all threads. size: texels of a side, a power of two. */
    MaterialSet buildMaterials(const std::filesystem::path &directory, uint32_t size);

} // namespace merutilm::biome
