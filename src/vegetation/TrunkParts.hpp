//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <array>
#include <cstdint>
#include <vector>
#include "TreeGenerator.hpp"

namespace merutilm::biome {

    // length of the mesh of a liana, and height of a panel of climbers (m)
    static constexpr float LIANA_LENGTH = 8.0f;
    static constexpr float CLIMBER_HEIGHT = 0.8f;

    /** Something on the trunk or a limb of one tree. Everything in the unscaled frame of the tree. */
    struct TreePart {
        TrunkPart part;
        uint8_t variant;

        // large leaves instead of ivy
        bool broad = false;

        // on the bark; on the axis of the trunk where radius > 0
        glm::vec3 local;

        // rad, away from the trunk: (sin, 0, cos)
        float angle;
        float size;

        // > 0: bent around a trunk of this radius, < 0: hangs down by so many metres, 0: rigid
        float radius = 0;

        // how much the radius of the trunk changes per metre upward
        float slope = 0;
        float tint = 1;
    };

    /** Up to where (m) a part is drawn; it shrinks into the trunk before. */
    constexpr float partRange(const TrunkPart part) {
        constexpr std::array<float, static_cast<size_t>(TrunkPart::COUNT)> RANGES = {45, 20, 30, 45, 45};
        return RANGES[static_cast<size_t>(part)];
    }

    /** Rigid parts stand in the TLAS, too, up to this distance (m). */
    static constexpr float PART_SHADOW_DISTANCE = 22.5f;

    /** Pure: what grows on a tree. treeSeed: of this one tree, damp: 0 .. 1, temperature: of its place (deg C). */
    std::vector<TreePart> partsOf(const TreeSpecies &species, const TrunkForm &form, uint32_t treeSeed, float damp, float temperature);

    /** Pure: the mesh of a part, +z away from the wood. Bark colours are factors on the bark of the tree. LOD 0 - 2. */
    VegetationMesh generatePart(TrunkPart part, uint32_t variant, uint32_t seed, uint32_t lod);

    /**
     * Adds a row of bracket fungi to a mesh: at: on the bark, out: away from it, up: where the caps are turned to. radius: m, of the wood. lying: the
     * row follows a trunk that lies on the ground, otherwise it climbs a standing one.
     */
    void addBrackets(VegetationMesh &mesh, uint32_t seed, uint32_t lod, glm::vec3 at, glm::vec3 out, glm::vec3 up, float size, float radius, bool lying);
} // namespace merutilm::biome
