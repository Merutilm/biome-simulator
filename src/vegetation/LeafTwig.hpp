//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>
#include <glm/glm.hpp>

namespace merutilm::biome {

    /** Shape of the leaves of a species: its leaf card, and its single leaves (the cells of NEEDLES hold ivy). Equal to leafLayer in materials.glsl. */
    enum class LeafShape : uint8_t { OVATE, SMALL, NEEDLES, OAK, MAPLE, GINKGO, BIRCH, LANCE, COUNT };

    /** The single leaves of a shape: three sound ones, then what has happened to the others. */
    enum class LeafCell : uint8_t { SOUND_A, SOUND_B, SOUND_C, YELLOW_TIP, HOLES, BITTEN, DEAD_TIP, YOUNG, COUNT };

    /** A leaf on a twig, in the uv of the leaf card (v from the base to the tip). */
    struct TwigLeaf {
        glm::vec2 base;

        // rad from the u axis; from the foot of the stalk to the tip
        float angle;
        float length;
        LeafCell cell;

        // factors on red and green, as they are stored in the vertices (TWIG_TONE_STEPS)
        glm::vec2 tone;

        // of TwigLayout::shoots
        uint32_t shoot;
    };

    struct TwigShoot {
        glm::vec2 from, to;
        float radius;

        // of the shoot it grows on, itself: the main one
        uint32_t parent;
    };

    /** What a leaf card shows, from the bottom to the top: later leaves lie on earlier ones. */
    struct TwigLayout {
        std::vector<TwigShoot> shoots;
        std::vector<TwigLeaf> leaves;
    };

    /** A point of a single leaf. */
    struct LeafSample {
        glm::vec3 color = {0, 0, 0};
        float height = 0;
        float roughness = 0.6f;

        // 0: beside the leaf or in a hole
        float coverage = 0;

        // across: how far the halves are folded up, along: how far the tip bends down
        glm::vec2 fold = {0, 0};
    };

    // both tones lie in 0 .. 2
    static constexpr float TWIG_TONE_STEPS = 31.0f;

    // cells of an atlas layer on one side; two shapes share a layer
    static constexpr uint32_t ATLAS_CELLS = 4;

    /** Rhombus with the area, the centre and the spread of the leaves on a card, in its uv: what shadow rays see of it. */
    struct LeafOutline {
        glm::vec2 centre;
        glm::vec2 extent;
    };

    // measured on the cards (leafOutline), by LeafShape
    constexpr std::array<LeafOutline, static_cast<size_t>(LeafShape::COUNT)> LEAF_OUTLINES = {{{{0.462f, 0.463f}, {0.317f, 0.462f}},
                                                                                                {{0.517f, 0.435f}, {0.213f, 0.396f}},
                                                                                                {{0.535f, 0.492f}, {0.139f, 0.516f}},
                                                                                                {{0.469f, 0.486f}, {0.325f, 0.438f}},
                                                                                                {{0.457f, 0.504f}, {0.303f, 0.475f}},
                                                                                                {{0.499f, 0.477f}, {0.329f, 0.450f}},
                                                                                                {{0.480f, 0.500f}, {0.333f, 0.425f}},
                                                                                                {{0.524f, 0.521f}, {0.261f, 0.402f}}}};

    /** Pure: the twig on the card of a shape (not for NEEDLES). */
    TwigLayout twigLayout(LeafShape shape);

    /** Pure: a single leaf at s along it (0 foot of the stalk .. 1 tip) and t across, both in lengths of the leaf. */
    LeafSample leafSample(LeafShape shape, LeafCell cell, float s, float t);

    /** Pure, slow: LEAF_OUTLINES of a shape; coverage: share of the card that its leaves and shoots cover. */
    LeafOutline leafOutline(LeafShape shape, float &coverage);

    /** Half the width of the widest leaf of a shape, in lengths. */
    float leafHalfWidth(LeafShape shape);

    /** Place of a point of a single leaf in its atlas layer (uv). */
    glm::vec2 leafAtlasUv(LeafShape shape, LeafCell cell, float s, float t);

    /** Lengths of a leaf per cell of the atlas: the same along and across. */
    float leafAtlasScale(LeafShape shape);
} // namespace merutilm::biome
