//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Small things on the ground: pieces that lie in the grass (leaves, twigs, stones, shells), what gathers at the foot of
// trunks and rocks, roots and dried puddles.

#pragma once
#include <cstdint>
#include "MeshBuilder.hpp"

namespace merutilm::biome {

    /** Kinds of the pieces of a tuft of GRASS_SPECIAL: groundPieceKind in ground_pieces.glsl, keep the order. */
    enum class GroundPiece : uint32_t {
        BROWN_LEAVES, AUTUMN_LEAVES, GINKGO_LEAVES, NEEDLES, TWIGS, CONES, NUTS, PEBBLES, CHIPS, SHELLS, SNAILS, DRIFT,
        PETALS, BAMBOO_LEAVES, BARK, COUNT
    };

    /** A cluster of pieces in the triangles of a grass tuft, 1 = the size of the tuft. y = 0: the ground. */
    VegetationMesh generateGroundPiece(uint32_t worldSeed, GroundPiece kind, uint32_t variant);

    /** What lies against the foot of things. */
    enum class MoundKind : uint32_t { LITTER, GRASS, SCREE, MOSS, DRIFT, COUNT };

    /** Radii (m) of the things at whose foot the three sizes of a mound lie: up to the first, up to the second, larger. */
    static constexpr std::array<float, 2> MOUND_SIZES = {0.25f, 0.60f};

    /** m, as far as a mound goes at most beyond the foot of a thing: its mesh grows with the radius of that, what gathers does not. */
    static constexpr float MOUND_REACH = 1.6f;

    /** Index in defaultSpecies() of the mound around a thing of a radius (m). */
    uint32_t moundSpecies(MoundKind kind, float foot);

    /** Index in defaultSpecies(). */
    uint32_t mudPlatesSpecies();

    namespace mesh {

        /**
         * Heap around a thing of radius 1 (or a small one of its own), 1 high, its torn rim below the ground.
         * species: moundKind, moundSize
         */
        void buildMound(MeshBuilder &mb, const TreeSpecies &species, Rng &rng, uint32_t lod);

        /** Bottom of a dried puddle, m: cracked mud whose plates curl up at their edges. */
        void buildMudPlates(MeshBuilder &mb, const TreeSpecies &species, Rng &rng, uint32_t lod);

        /** The foot of a trunk as buildWood makes it: direction of angle a = side * cos(a) + up * sin(a). */
        struct RootPlate {
            RootFlare flare;
            glm::vec3 side;
            glm::vec3 up;
        };

        /** Roots that go on from the lobes of a trunk, dive into the ground and come up again. y = 0: the ground. */
        void buildRoots(MeshBuilder &mb, const RootPlate &plate, const TreeSpecies &species, Rng &rng, uint32_t lod);

        /** Mean radius (m) of the wood or the rock of a mesh where the plane at the height y cuts it, 0: it does not. */
        float footRadius(const VegetationMesh &mesh, float y);
    } // namespace mesh
} // namespace merutilm::biome
