//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <cstdint>
#include <optional>
#include <glm/glm.hpp>
#include "TreeGenerator.hpp"

namespace merutilm::biome {

    /** A nest in the unscaled frame of its tree. */
    struct Nest {
        // of its underside, in a fork
        glm::vec3 at;

        // rad, turn around the vertical
        float turn;

        // of the mesh (buildNest)
        float size;
        uint32_t variant;
    };

    /** As far as nests are drawn whole and at all (m): they shrink into the fork in between. */
    static constexpr float NEST_WHOLE = 35.0f;
    static constexpr float NEST_REACH = 45.0f;

    /** Whether birds have built in this tree, and in which fork. form: of its LOD 0, height: m, unscaled, dice: a number of its own */
    std::optional<Nest> nestIn(const TreeSpecies &species, const TrunkForm &form, float height, uint32_t dice);
} // namespace merutilm::biome
