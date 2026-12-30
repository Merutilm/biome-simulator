//
// Created by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

namespace merutilm::biome {

    /** What moves together. The legs of the right side follow the left ones by LEG_BONES. */
    enum class Bone : uint8_t {
        PELVIS, LOIN, CHEST, NECK, NECK_TOP, HEAD, EAR_LEFT, EAR_RIGHT, TAIL, TAIL_TIP, TRUNK, TRUNK_MIDDLE, TRUNK_LOW, TRUNK_TIP,
        SCAPULA, HUMERUS, RADIUS, METACARPUS, FORE_HOOF, FEMUR, TIBIA, METATARSUS, HIND_HOOF
    };
    inline constexpr size_t LEG_BONES = 9;
    inline constexpr size_t BONES = static_cast<size_t>(Bone::HIND_HOOF) + 1 + LEG_BONES;

    /** The same bone of the other side. */
    constexpr Bone mirroredBone(const Bone bone) {
        if (bone == Bone::EAR_LEFT) return Bone::EAR_RIGHT;
        return bone >= Bone::SCAPULA ? static_cast<Bone>(static_cast<size_t>(bone) + LEG_BONES) : bone;
    }

    /** A strand of flesh: ellipses across a line through its nodes. */
    struct Flesh {
        struct Node {
            glm::vec3 at;

            // m, half the width (x) and half the thickness across the strand in the plane from head to tail
            float wide;
            float high;

            // that carries it from here to the next node
            Bone bone;
        };
        std::vector<Node> nodes;

        // m, over which it melts into the others
        float blend = 0.03f;
    };

    /** The body as a smooth sum of strands: a distance to its skin, and which bones move a point of it. */
    class FleshField {
    public:
        struct Weights {
            std::array<uint8_t, 4> bones = {};
            std::array<float, 4> shares = {1.0f, 0.0f, 0.0f, 0.0f};
        };

    private:
        /** A short straight piece of a strand. */
        struct Piece {
            glm::vec3 from;
            glm::vec3 way;
            float square;
            float wide0, wide1;
            float high0, high1;
            uint32_t strand;

            // place along the strand in nodes, at both ends
            float along0, along1;
        };
        std::vector<Flesh> strands = {};
        std::vector<Piece> pieces = {};
        glm::vec3 low = glm::vec3(1e9f);
        glm::vec3 high = glm::vec3(-1e9f);

        // a grid over the body with the pieces that matter in each of its cells
        float cell = 0;
        glm::ivec3 size = {};
        std::vector<std::vector<Piece>> cells = {};

    public:
        explicit FleshField(std::vector<Flesh> flesh);

        /** m, roughly; < 0 inside. */
        [[nodiscard]] float distance(const glm::vec3 &p) const;

        /** Unit length, out of the body. */
        [[nodiscard]] glm::vec3 normal(const glm::vec3 &p) const;

        /** The nearest point of the skin to a point that is near to it. */
        [[nodiscard]] glm::vec3 onSkin(glm::vec3 p, int32_t rounds = 2) const;

        [[nodiscard]] Weights weights(const glm::vec3 &p) const;

        /** The four bones with the greatest shares, which sum up to 1. */
        [[nodiscard]] static Weights strongest(std::array<float, BONES> sums);

        [[nodiscard]] const glm::vec3 &lowest() const { return low; }

        [[nodiscard]] const glm::vec3 &highest() const { return high; }

    private:
        void sort();

        /** The pieces that matter at a point. */
        [[nodiscard]] const std::vector<Piece> &near(const glm::vec3 &p) const;

        /** Distance to a piece; share: 0 .. 1 along it. */
        static float distanceTo(const Piece &piece, const glm::vec3 &p, float &share);
    };
} // namespace merutilm::biome
