//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

namespace merutilm::biome {

    /** Mirrors Vertex in animals.vert. */
    struct AnimalVertex {
        // m, for scale 1; y up, z toward the head
        glm::vec3 position;

        // AnimalMeshes::Part
        uint32_t part;
        glm::vec3 normal;

        // 0 .. 1: colour of the feathers or the scales .. white, -1: .. black
        float shade;
    };

    /** The bodies of birds and fish: rings of points joined to tubes, and flat wings and fins. */
    class AnimalMeshes {
    public:
        /** What moves together, see animals.vert. */
        enum class Part : uint32_t { BODY, WING, TAIL };

        struct Range {
            uint32_t first;
            uint32_t count;
        };

    private:
        /** An ellipse across the way of a tube. */
        struct Ring {
            glm::vec3 centre;
            float wide;
            float high;
            float shade = 0;
        };

        std::vector<AnimalVertex> vertices = {};

        // in the order of AnimalKind
        std::array<Range, 2> ranges = {};

    public:
        AnimalMeshes();

        [[nodiscard]] const std::vector<AnimalVertex> &getVertices() const { return vertices; }

        [[nodiscard]] const std::array<Range, 2> &getRanges() const { return ranges; }

    private:
        /** A tube through the rings, which stand across the line between their neighbours. belly: shade of its lower side */
        void addTube(const std::vector<Ring> &rings, Part part, uint32_t sides, float belly = 0);

        /** A flat triangle fan around the first point, seen from both sides. */
        void addFan(const std::vector<glm::vec3> &outline, Part part, float shade, float tipShade);

        void addBird();

        void addFish();
    };
} // namespace merutilm::biome
