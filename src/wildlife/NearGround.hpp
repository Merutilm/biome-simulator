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
        using Looks = std::vector<std::pair<uint64_t, Point>>;
        std::unordered_map<uint64_t, Point> corners = {};
        std::vector<glm::ivec2> wanted = {};
        std::future<Looks> looks = {};

    public:
        /** Forgets all of it, as in another world. */
        void clear();

        /** Once per frame: takes in what has been looked at, and sends for the corners that were missing. */
        void update(uint32_t seed);

        /** Whether the cell under a place is known; if not, it will be soon. */
        bool knows(const glm::dvec2 &at);

        /** The ground at a place; nothing where the cell is not known or a wall. */
        [[nodiscard]] std::optional<Point> at(const glm::dvec2 &at) const;

        /** The ground at any place as the world has it, not the mesh: takes about 0.3 ms. */
        [[nodiscard]] static Point lookAt(const glm::dvec2 &at, uint32_t seed);

        /** The ground at a corner, where the mesh has it. */
        [[nodiscard]] static Point cornerAt(const glm::ivec2 &corner, uint32_t seed);

    private:
        [[nodiscard]] static uint64_t keyOf(const glm::ivec2 &corner);
    };
} // namespace merutilm::biome
