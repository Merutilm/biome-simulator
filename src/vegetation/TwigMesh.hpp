//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <cstdint>
#include "LeafTwig.hpp"
#include "TreeGenerator.hpp"

namespace merutilm::biome {

    /**
     * Vertices of a twig (KIND_TWIG, tree_details.glsl), in the frame of the leaf card it replaces:
     * position.xy place on the card (uv), position.z a whole number: bits 0-5 bend, 6-15 lift, 16-22 rank (TwigHeights);
     * packed: bits 0-15 uv in the atlas (1 / 256), 16-20 and 21-25 tones of red and green, 26-29 direction in which the leaf leans (1 / 16 of
     * a turn from the u axis), 30-31 LEAF, or BARK for the shoots.
     */
    struct TwigHeights {
        // lift above the card in its lengths: from -LIFT to LIFT
        static constexpr float LIFT = 0.4f;
        static constexpr float LIFT_STEPS = 1023.0f;

        // what the bent leaves of LOD 0 rise above the flat ones of LOD 1
        static constexpr float BEND = 0.02f;
        static constexpr float BEND_STEPS = 63.0f;

        float lift;
        float bend;
        uint32_t rank;

        [[nodiscard]] float pack() const;

        static TwigHeights unpack(float packed);
    };

    /**
     * Pure: the twig of a shape with every leaf by itself. LOD 0: bent leaves with a fold, LOD 1: two triangles for each of them.
     * The variants lift the leaves in different ways, their places on the card are the same.
     */
    VegetationMesh generateTwig(LeafShape shape, uint32_t seed, uint32_t lod);
} // namespace merutilm::biome
