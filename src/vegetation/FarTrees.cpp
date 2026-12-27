//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "FarTrees.hpp"

#include <stdexcept>
#include "../terrain/Climate.hpp"
#include "PlantPlacement.hpp"
#include "TreeGenerator.hpp"

namespace merutilm::biome {

    namespace {
        FarTrees::Shape shapeOf(const TreeSpecies &s) {
            using Form = FarTrees::Form;
            Form form = Form::NONE;
            float radius = s.crownRadius;
            float base = s.crownBase;
            glm::vec2 heights = s.height;
            const float height = 0.5f * (s.height.x + s.height.y);
            switch (s.archetype) {
                case TreeArchetype::SPACE_COLONIZATION:
                    form = Form::ROUND;
                    if (s.crownShape == CrownShape::TIERS) form = Form::TIERS;
                    if (s.crownShape == CrownShape::UMBRELLA) {
                        // insideCrown: only the upper part of the crown is filled
                        form = Form::CAP;
                        base = glm::mix(base, 1.0f, 0.55f);
                    }
                    if (s.crownShape == CrownShape::COLUMN) {
                        form = Form::COLUMN;
                        radius = 0.72f * radius + 3.0f * s.leafSize / height;
                    }

                    // the few large leaves of the last LOD reach beyond the branches
                    base -= 4.0f * s.leafSize / height;
                    heights += 2.5f * s.leafSize;
                    if (s.leafless) form = Form::NONE;
                    break;
                case TreeArchetype::CONIFER:
                    form = Form::CONE;
                    radius += 0.3f / height;
                    break;
                case TreeArchetype::PALM:
                    // the fronds hang down from the top
                    form = s.stiffFronds ? Form::NONE : Form::CAP;
                    radius = 0.8f * (s.frondLength > 0 ? s.frondLength : 4.25f) / height;
                    base = 0.82f;
                    break;
                case TreeArchetype::BAMBOO:
                    form = Form::COLUMN;
                    radius = 0.33f;
                    base = 0.15f;
                    break;
                default: break;
            }
            return {.size = {heights, radius, base}, .color = {s.leafColor, static_cast<float>(form)}};
        }
    } // namespace

    size_t FarTrees::indexOf(const Biome biome, const uint32_t temperature, const uint32_t humidity, const uint32_t lot) {
        return ((static_cast<size_t>(biome) * TEMPERATURES + temperature) * HUMIDITIES + humidity) * LOTS + lot;
    }

    uint32_t FarTrees::speciesOf(const Biome biome, const uint32_t temperature, const uint32_t humidity, const uint32_t lot) const {
        const size_t i = indexOf(biome, temperature, humidity, lot);
        return lots[i / 4] >> (8 * (i % 4)) & 0xFFu;
    }

    FarTrees FarTrees::create() {
        const auto &species = defaultSpecies();
        if (species.size() > NOTHING) throw std::logic_error("more species than FarTrees::SPECIES");
        FarTrees far;
        far.shapes.resize(SPECIES, Shape{});
        for (size_t s = 0; s < species.size(); ++s) far.shapes[s] = shapeOf(species[s]);
        far.lots.resize(static_cast<size_t>(Biome::COUNT) * TEMPERATURES * HUMIDITIES * LOTS / 4);
        for (uint32_t b = 0; b < static_cast<uint32_t>(Biome::COUNT); ++b) {
            const Biome biome = static_cast<Biome>(b);
            for (uint32_t i = 0; i < TEMPERATURES * HUMIDITIES * LOTS; ++i) {
                const uint32_t lot = i % LOTS, h = i / LOTS % HUMIDITIES, t = i / LOTS / HUMIDITIES;
                const BiomeSample place = {.primary = biome,
                                           .secondary = biome,
                                           .blend = 0,
                                           .temperature = COLDEST + TEMPERATURE_STEP * static_cast<float>(t),
                                           .humidity = static_cast<float>(h) / (HUMIDITIES - 1)};

                // a flora does not depend on the climate: the first row again
                const bool known = !floraOf(biome).empty() && i >= LOTS;
                const uint32_t chosen = known ? far.speciesOf(biome, 0, 0, lot)
                                              : static_cast<uint32_t>(treeSpeciesAt(biome, climate::species_climate(place, biome),
                                                                                    (static_cast<float>(lot) + 0.5f) / LOTS)
                                                                              .value_or(NOTHING));
                const size_t index = indexOf(biome, t, h, lot);
                far.lots[index / 4] |= chosen << (8 * (index % 4));
            }
        }
        return far;
    }
} // namespace merutilm::biome
