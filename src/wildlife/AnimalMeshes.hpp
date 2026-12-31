//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>
#include "Animal.hpp"

namespace merutilm::biome {

    /** Mirrors Vertex in animals.vert. */
    struct AnimalVertex {
        // m, for scale 1; y up, z toward the head
        glm::vec3 position;

        // AnimalMeshes::Part
        uint32_t part;
        glm::vec3 normal;

        // 0 .. 1: colour of the feathers or the scales .. white, -1: .. black; insects: 0 at the root of a wing .. 1 at its edge
        float shade;
    };

    /** The bodies of birds, fish and insects: rings of points joined to tubes, and flat wings and fins. */
    class AnimalMeshes {
    public:
        /** What moves together, see animals.vert. */
        enum class Part : uint32_t { BODY, WING, TAIL, HIND_WING };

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
        std::array<Range, ANIMAL_KINDS> ranges = {};

    public:
        AnimalMeshes();

        [[nodiscard]] const std::vector<AnimalVertex> &getVertices() const { return vertices; }

        [[nodiscard]] const std::array<Range, ANIMAL_KINDS> &getRanges() const { return ranges; }

    private:
        /** A tube through the rings, which stand across the line between their neighbours. belly: shade of its lower side */
        void addTube(const std::vector<Ring> &rings, Part part, uint32_t sides, float belly = 0);

        /** A flat triangle fan around the first point, seen from both sides. */
        void addFan(const std::vector<glm::vec3> &outline, Part part, float shade, float tipShade);

        void addBird();

        void addFish();

        /** 1 m from wing to wing. moth: broader wings that point backward */
        void addButterfly(bool moth);

        /** 1 m from the head to the end. */
        void addBee();

        /** 1 m from the head to the end. */
        void addDragonfly();
    };
} // namespace merutilm::biome
