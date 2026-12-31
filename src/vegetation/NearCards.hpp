//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <cstdint>
#include <vector>
#include "TreeGenerator.hpp"

namespace merutilm::biome {

    /** The leaf cards of a tree in cells of 1 m: finds the ones close to the eye quickly. Everything in the unscaled frame of the tree. */
    class NearCards {
    public:
        struct Card {
            glm::vec3 centre;

            // from its base to its tip
            float length;

            // number of its first vertex in the mesh; the other three follow
            uint32_t first;
        };

        struct Near {
            Card card;

            // lengths of the card between it and the eye
            float lengths;
        };

    private:
        struct Cell {
            glm::vec3 centre;

            // of the centres of its cards around the middle of the cell
            float radius;
            float longest;
            uint32_t begin, end;
        };

        std::vector<Card> cards = {};
        std::vector<Cell> cells = {};

    public:
        explicit NearCards(const VegetationMesh &mesh);

        /** Appends the cards that are less than reach of their lengths away from the eye. */
        void within(const glm::vec3 &eye, float reach, std::vector<Near> &out) const;

        [[nodiscard]] const std::vector<Card> &all() const { return cards; }

        /** Length of the longest card. */
        [[nodiscard]] float longest() const;
    };
} // namespace merutilm::biome
