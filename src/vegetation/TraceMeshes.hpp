//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// What animals build: the mounds of earth at their burrows, and nests.

#pragma once
#include <cstdint>
#include "MeshBuilder.hpp"

namespace merutilm::biome::mesh {

    // of the four variants of a burrow, those from this one on are given up: fallen in and flat
    constexpr uint32_t OLD_BURROW = 2;

    // of each two the second lies on ground steeper than this
    constexpr float BURROW_STEEP = 0.07f;

    /** Shape of a mound at a burrow (m), for scale 1. The mouth opens toward +z, y = 0 is the ground. */
    struct BurrowShape {
        // of the hump behind the mouth, and of the heap of earth in front of it
        float height = 0.36f;
        float heap = 0.09f;

        // half the width and height of the mouth, height of its middle: the ground must not show in it
        glm::vec2 mouth = {0.115f, 0.085f};
        float middle = 0.145f;

        // of the whole mound, 1: some 1.1 m around the mouth
        float extent = 1.0f;

        // how much the ground falls per m toward the front, the mound lies along it
        float slope = 0.035f;

        // m, how far the tube leads into the earth
        float depth = 0.42f;
    };

    [[nodiscard]] BurrowShape burrowShape(uint32_t variant);

    /** The skin of the mound goes over into the wall of the tube, so that one looks into a hole. */
    void buildBurrow(MeshBuilder &mb, Rng &rng, glm::vec3 color, uint32_t variant, uint32_t lod);

    /**
     * A nest of a bird, a cup 0.36 m across, woven of dry stalks with bent twigs around it: the middle of its underside at the origin,
     * no shadow of its own. Some 1400 triangles.
     */
    void buildNest(MeshBuilder &mb, Rng &rng, glm::vec3 color);
} // namespace merutilm::biome::mesh
