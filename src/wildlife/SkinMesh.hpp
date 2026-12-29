//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#pragma once
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>
#include "FleshField.hpp"

namespace merutilm::biome {

    /** A closed net of triangles. */
    struct SkinMesh {
        std::vector<glm::vec3> points = {};
        std::vector<glm::uvec3> triangles = {};

        /** The skin of a body, with points about cell (m) apart. */
        static SkinMesh wrap(const FleshField &field, float cell);

        /** With at most so many triangles: the edges whose loss is seen least go first (Garland and Heckbert 1997). */
        [[nodiscard]] SkinMesh simplified(size_t most) const;
    };
} // namespace merutilm::biome
