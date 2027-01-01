//
// Created by Claude Opus 5.6 on 2027-01-01.
//

#pragma once
#include <cstdint>
#include <future>
#include <glm/glm.hpp>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>
#include "terrain/Flood.hpp"

namespace merutilm::biome {

    /**
     * The ground near the camera as its mesh is drawn: flat between the corners of cells of Constants::BASE_VOXEL, so that it cuts
     * the crests off and fills the hollows by up to 20 cm. As DrawnGround, but for the frame thread: the corners are looked at in the
     * background, each of them once.
     */
    class NearGround {
    public:
        struct Point {
            // m, of the ground, and of the water of rivers, lakes and swamps there (far below without any)
            float height;
            float water;
        };

    private:
        // corners that are kept, and that are looked at in one go
        static constexpr size_t MOST = 6000;
        static constexpr size_t BATCH = 48;

        // m between the corners of a cell, from which on it belongs to a wall: the mesh is not flat between them
        static constexpr float WALL = 3.0f;

        /** A corner in dry weather, and what a flood does to it. */
        struct Corner {
            float height;

            // m, above it the water stands: of the river without a flood as in Point, and the height that the flood counts from
            float water;
            float base = 0;
            calc::FloodGround flood = {};
        };

        using Looks = std::vector<std::pair<uint64_t, Corner>>;
        calc::FloodField field = {};
        std::unordered_map<uint64_t, Corner> corners = {};
        std::vector<glm::ivec2> wanted = {};
        std::future<Looks> looks = {};

    public:
        /** Forgets all of it, as in another world. */
        void clear();

        /** Once per frame: takes in what has been looked at, and sends for the corners that were missing. */
        void update(uint32_t seed, const calc::FloodField &flood = {});

        [[nodiscard]] const calc::FloodField &getFlood() const { return field; }

        /** Whether the cell under a place is known; if not, it will be soon. */
        bool knows(const glm::dvec2 &at);

        /** The ground at a place; nothing where the cell is not known or a wall. */
        [[nodiscard]] std::optional<Point> at(const glm::dvec2 &at) const;

        /** The ground at any place as the world has it, not the mesh: takes about 0.3 ms. */
        [[nodiscard]] static Point lookAt(const glm::dvec2 &at, uint32_t seed, const calc::FloodField &flood = {});

        /** The ground at a corner, where the mesh has it, in dry weather. */
        [[nodiscard]] static Point cornerAt(const glm::ivec2 &corner, uint32_t seed);

    private:
        [[nodiscard]] static Corner cornerOf(const glm::ivec2 &corner, uint32_t seed);

        [[nodiscard]] static uint64_t keyOf(const glm::ivec2 &corner);
    };
} // namespace merutilm::biome
