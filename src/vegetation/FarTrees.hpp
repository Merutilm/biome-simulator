//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <cstdint>
#include <vector>
#include <glm/glm.hpp>
#include "../terrain/BiomeTable.hpp"

namespace merutilm::biome {

    /**
     * What far_trees.vert has to know about the trees near the camera, so that the ones in the distance are the same: the
     * shape of every species, and for every biome and climate which species a lot draws (as placePlants does).
     */
    struct FarTrees {
        /** Outline of a species in the distance (far_trees.frag). NONE: not drawn (rocks, dead trees, cacti). */
        enum class Form : uint32_t { NONE, ROUND, CONE, CAP, COLUMN, TIERS };

        /** FarTree in far_trees.vert. */
        struct Shape {
            // x, y: least and greatest height (m), z: radius of the crown / height, w: where the crown starts / height
            glm::vec4 size;

            // rgb: TreeSpecies::leafColor, w: Form
            glm::vec4 color;
        };

        // the climates between which a lot chooses: also in far_trees.vert
        static constexpr uint32_t TEMPERATURES = 16;
        static constexpr float COLDEST = -30.0f;
        static constexpr float TEMPERATURE_STEP = 5.0f;
        static constexpr uint32_t HUMIDITIES = 8;
        static constexpr uint32_t LOTS = 32;
        static constexpr uint32_t SPECIES = 128;

        /** A lot with which nothing is drawn: SPECIES - 1, a shape without form. */
        static constexpr uint32_t NOTHING = SPECIES - 1;

        // SPECIES of them, by species
        std::vector<Shape> shapes;

        // species, 8 bits each: [biome][temperature][humidity][lot]
        std::vector<uint32_t> lots;

        /** Pure: the tables of defaultSpecies(). */
        static FarTrees create();

        [[nodiscard]] uint32_t speciesOf(Biome biome, uint32_t temperature, uint32_t humidity, uint32_t lot) const;

    private:
        static size_t indexOf(Biome biome, uint32_t temperature, uint32_t humidity, uint32_t lot);
    };
} // namespace merutilm::biome
