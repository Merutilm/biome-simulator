//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <cstdint>
#include <optional>
#include <vector>
#include <glm/glm.hpp>
#include "MeshBuilder.hpp"
#include "TreeGenerator.hpp"

namespace merutilm::biome {

    /** A nest in the unscaled frame of its tree. */
    struct Nest {
        // of its underside, between branches that hold it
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

    /**
     * Pure: where the branches of a tree can hold a nest. They touch it from below or from the sides, and none of them runs through
     * the cup or through the room of the bird above it.
     */
    std::vector<TrunkForm::Seat> nestSeats(const TreeSpecies &species, const mesh::Skeleton &sk);

    /** Whether birds have built in this tree, and in which of its seats. form: of its LOD 0, height: m, unscaled, dice: a number of its own */
    std::optional<Nest> nestIn(const TreeSpecies &species, const TrunkForm &form, float height, uint32_t dice);
} // namespace merutilm::biome
