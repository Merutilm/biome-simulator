//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <glm/glm.hpp>
#include <vector>
#include "MammalPlan.hpp"

namespace merutilm::biome {

    /** Mirrors Vertex in mammals.vert. */
    struct MammalVertex {
        // m, at rest
        glm::vec3 position;

        // octahedral, two signed 16 bits
        uint32_t normal;

        // square roots of the colour, 8 bits each; the highest: 0 smooth .. 255 fur
        uint32_t colour;

        // four bones and how much each of them moves it, 8 bits each
        uint32_t bones;
        uint32_t shares;

        // 8 bits: open sky, 8 bits: CoatPlan::pattern, 1 bit each: only males have it, only females, an eyelid; 13 bits: radius of the eyelid (1e-5 m)
        uint32_t looks;
    };

    static_assert(sizeof(MammalVertex) == 32);

    /** The bodies of all mammals, each in several degrees of detail. The build computes them once and packs them into a file. */
    class MammalMeshes {
    public:
        static constexpr size_t DETAILS = 4;

        struct Range {
            uint32_t firstIndex = 0;
            uint32_t indices = 0;
            uint32_t firstVertex = 0;
        };

        struct Body {
            std::vector<MammalVertex> vertices = {};
            std::vector<uint32_t> indices = {};
        };

    private:
        // triangles of the skin; ears, horns and eyes come on top
        static constexpr std::array<size_t, DETAILS> TRIANGLES = {14000, 4600, 1400, 420};
        std::vector<MammalVertex> vertices = {};
        std::vector<uint32_t> indices = {};
        std::array<std::array<Range, DETAILS>, MAMMALS> ranges = {};

    public:
        /** Seconds, on all threads. */
        static MammalMeshes computed();

        static MammalMeshes load(const std::filesystem::path &path);

        void save(const std::filesystem::path &path) const;

        [[nodiscard]] const std::vector<MammalVertex> &getVertices() const { return vertices; }

        [[nodiscard]] const std::vector<uint32_t> &getIndices() const { return indices; }

        [[nodiscard]] const Range &rangeOf(const Mammal mammal, const size_t detail) const { return ranges[static_cast<size_t>(mammal)][detail]; }

        /** One body in all its degrees of detail. */
        static std::array<Body, DETAILS> build(const MammalPlan &plan);

        /** All strands of flesh of a mammal. */
        static std::vector<Flesh> fleshOf(const MammalPlan &plan);
    };
} // namespace merutilm::biome
