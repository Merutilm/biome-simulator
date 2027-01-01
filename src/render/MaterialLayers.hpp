//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <cstdint>

namespace merutilm::biome {

    /**
     * Layers of the two material arrays (MaterialSet), equal to MAT_* in shaders/include/materials.glsl. BARK, the leaf
     * cards and atlases, SALT, MOSS, BIRCH_BARK and BLOSSOMS are computed, CINDERS is mixed of two scans, the others are scans (tools/material_pack).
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
        constexpr uint32_t BEDDED_ROCK = 15;
        constexpr uint32_t SANDSTONE = 16;
        constexpr uint32_t LIMESTONE = 17;
        constexpr uint32_t MOSSY_ROCK = 18;
        constexpr uint32_t FOREST_FLOOR = 19;
        constexpr uint32_t MUD = 20;
        constexpr uint32_t LATERITE = 21;
        constexpr uint32_t CINDERS = 22;
        constexpr uint32_t RED_SAND = 23;
        constexpr uint32_t SCREE = 24;
        constexpr uint32_t PEBBLES = 25;

        // from here on: bark of one kind of tree
        constexpr uint32_t PINE_BARK = 26;
        constexpr uint32_t OAK_BARK = 27;
        constexpr uint32_t PALM_BARK = 28;
        constexpr uint32_t REDWOOD_BARK = 29;
        constexpr uint32_t PLANE_BARK = 30;
        constexpr uint32_t CHERRY_BARK = 31;
        constexpr uint32_t BIRCH_BARK = 32;

        // from here on: leaf cards of single shapes (LeafShape from OAK on), then their single leaves, two shapes per layer
        constexpr uint32_t LEAF_CARDS = 33;
        constexpr uint32_t LEAF_ATLAS = 38;

        // four cards of blossoms of a cherry
        constexpr uint32_t BLOSSOMS = 42;
        constexpr uint32_t COUNT = 43;
    } // namespace MaterialLayer
} // namespace merutilm::biome
