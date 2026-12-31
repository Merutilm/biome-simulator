//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <cstdint>
#include "TreeGenerator.hpp"

namespace merutilm::biome {

    /**
     * A tuft of water weed as generateGrassTuft makes them: 45 indices, unit height, upright; the water bends it in grass.vert.
     * form: 0, 1: long ribbons, 2, 3: feathery stems
     */
    VegetationMesh generateWaterWeed(uint32_t seed, uint32_t form);
} // namespace merutilm::biome
