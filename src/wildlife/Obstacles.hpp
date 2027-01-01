//
// Created by Claude Opus 5.6 on 2027-01-01.
//

#pragma once
#include <array>
#include <cstdint>
#include <future>
#include <glm/glm.hpp>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>
#include "vegetation/PlantPlacement.hpp"

namespace merutilm::biome {

    /**
     * What no animal walks through near the camera: boulders, fallen logs, trunks and the stones of ruins, seen from above. For the
     * frame thread: the cells around the animals are looked at in the background, each of them once.
     */
    class Obstacles {
    public:
        /** A line with round ends, as thick as its radius (m). */
        struct Block {
            glm::dvec2 from;
            glm::dvec2 to;
            float radius;
        };

    private:
        // squares along the edge of a PLANT_CELL, each with the blocks that reach into it
        static constexpr int32_t SQUARES = 8;
        static constexpr double SQUARE = PLANT_CELL / SQUARES;

        // cells that are kept
        static constexpr size_t MOST = 48;
        using Cell = std::array<std::vector<Block>, SQUARES * SQUARES>;
        std::unordered_map<uint64_t, Cell> cells = {};
        std::vector<glm::ivec2> wanted = {};
        std::future<std::pair<uint64_t, Cell>> look = {};

    public:
        /** Forgets all of them, as in another world. */
        void clear();

        /** Once per frame: takes in the cell that has been looked at, and sends for the next one. */
        void update(uint32_t seed);

        /** Whether everything within reach (m) of a place is known; if not, it will be soon. */
        bool knows(const glm::dvec2 &at, double reach);

        /** The way (m) out of the blocks that a body stands in: a line from its rump to its muzzle, half as wide as wide. */
        [[nodiscard]] glm::dvec2 wayOut(const glm::dvec2 &rump, const glm::dvec2 &muzzle, float wide) const;

        /** The direction closest to yaw in which a body can walk so far (m) from a place, if there is one. side: > 0 where it went around to the left before, 0 straight on */
        [[nodiscard]] std::optional<float> wayAround(const glm::dvec2 &at, float yaw, double far, float wide, float side) const;

        /** Pure, thread-safe: the blocks whose middle lies in a cell (PLANT_CELL). */
        [[nodiscard]] static std::vector<Block> blocksIn(uint32_t seed, const glm::ivec2 &cell);

    private:
        /** Calls use for each block in the squares between two corners; some come twice. */
        template<typename Use>
        void eachWithin(const glm::dvec2 &low, const glm::dvec2 &high, const Use &use) const;

        [[nodiscard]] static uint64_t keyOf(const glm::ivec2 &cell);
    };
} // namespace merutilm::biome
