//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Where the small things on the ground stand: mounds and roots at the foot of the plants, dried puddles.

#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>
#include <glm/glm.hpp>
#include "../terrain/Climate.hpp"
#include "GroundMeshes.hpp"
#include "PlantPlacement.hpp"

namespace merutilm::biome {

    /** The ground around a place as a surface of second degree: height = level + slope . o + bend.x o.x^2 + bend.y o.y^2 + bend.z o.x o.y (m). */
    struct GroundPatch {
        float level = 0;
        glm::vec2 slope = {0, 0};
        glm::vec3 bend = {0, 0, 0};

        // m, the largest distance between it and the samples
        float error = 0;

        [[nodiscard]] float height(const glm::vec2 o) const {
            return level + glm::dot(slope, o) + bend.x * o.x * o.x + bend.y * o.y * o.y + bend.z * o.x * o.y;
        }
    };

    /**
     * The drawn ground under a heap, which reaches over its folds: heights at 6 x 6 corners of the smallest voxels around its middle
     * (reliefUnder in vegetation.vert reads it in place of an instance).
     */
    struct GroundRelief {
        static constexpr int32_t ACROSS = 6, BEFORE = 2;

        // three of 10 bits each, STEP above the plane through the middle; 8 .. 1023, so that no word is a strange float
        std::array<uint32_t, ACROSS * ACROSS / 3> heights = {};

        // m from the first corner to the middle of the heap
        glm::vec2 middle = {0, 0};

        // how far the heap goes beyond its foot, 1: as far as its mesh
        float reach = 1;
        uint32_t unused = 0;

        void set(glm::ivec2 corner, float above);

        /** m above the plane through the middle. o: m beside it */
        [[nodiscard]] float height(glm::vec2 o) const;

    private:
        static constexpr float STEP = 0.005f;
        static constexpr int32_t PLANE = 516;

        [[nodiscard]] float at(glm::ivec2 corner) const;
    };
    static_assert(sizeof(GroundRelief) == 64);

    /**
     * The ground as it is drawn near the camera: the density at the corners of the smallest voxels and straight lines between
     * them, some cm beside calc::surface_height. Remembers what it has worked out.
     */
    class DrawnGround {
        uint32_t seed;
        std::unordered_map<uint64_t, float> corners = {};

    public:
        explicit DrawnGround(const uint32_t seed) : seed(seed) {}

        /** Height (m), NaN where the ground hangs over. */
        [[nodiscard]] float height(glm::dvec2 xz);

        /** Height at the corner of a voxel, NaN where the ground hangs over. */
        [[nodiscard]] static float cornerOf(const calc::TerrainColumn &column, uint32_t seed);

        /** The patch that fits best up to reach (m) along an axis and up to across beside it. */
        [[nodiscard]] std::optional<GroundPatch> patch(glm::dvec2 centre, glm::vec2 axis, float reach, float across);

        /** The ground up to reach (m) around a place against the plane with a slope through it, nothing where it hangs over. */
        [[nodiscard]] std::optional<GroundRelief> relief(glm::dvec2 centre, glm::vec2 slope, float reach);

    private:
        [[nodiscard]] float corner(glm::ivec2 at);
    };

    enum class GroundPart : uint8_t { MOUND, ROOTS, MUD_PLATES };

    /** One small thing on the ground. */
    struct GroundThing {
        // on the drawn ground
        glm::dvec3 position;
        GroundPart part;
        float yaw = 0;

        // ROOTS: of the tree, MOUND: factor on the radius of its foot, or the radius (m) without a host
        float scale = 1;

        // MOUND: m
        float height = 0;
        MoundKind mound = MoundKind::LITTER;

        // MaterialLayer, soil: groundSoil
        uint32_t material = 0;
        uint32_t soil = 0;

        // the plant at whose foot it is, UINT16_MAX: none
        uint16_t host = UINT16_MAX;
        uint8_t hostVariant = 0;
        uint8_t variant = 0;

        // m: from there on it sinks into the ground
        float seen = 0;

        // ROOTS: Plant::tint, Plant::damp, Plant::frozen of the tree
        float tint = 1;
        float damp = 0;

        // like Plant::snow. ROOTS: of the tree, MOUND: of the ground there
        uint8_t snow = 0;
        bool frozen = false;

        // MOUND: level and slope only, the rest is in relief
        GroundPatch ground = {};
        GroundRelief relief = {};
    };

    /** The two biomes of the ground (6 bits each), the share of the second (0 .. 63) and of moss (0 .. 63): VegetationInstanceGpu::foot.w. */
    uint32_t groundSoil(const BiomeSample &there);

    /** biomeGroundLayer in terrain_shading.glsl. */
    uint32_t groundLayer(Biome biome);

    /** Pure, thread-safe: the things in a placement cell. */
    std::vector<GroundThing> placeGroundThings(uint32_t seed, glm::ivec2 cell);
} // namespace merutilm::biome
