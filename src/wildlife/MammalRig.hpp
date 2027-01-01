//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#pragma once
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include "MammalPlan.hpp"

namespace merutilm::biome {

    /** Moves the bones of a mammal: the feet go where the gait puts them, and the legs follow them within their joints. */
    class MammalRig {
    public:
        struct State {
            // cycles of the gait
            float phase = 0;

            // m/s for scale 1
            float speed = 0;

            // 0 .. 1: looks around .. eats
            float head = 0;

            // rad to its left, where it looks
            float look = 0;

            // m of rise per m toward the head
            float slope = 0;

            // s, and what tells the animals apart
            float time = 0;
            float luck = 0;

            // 0 .. 1: how many flies there are, and calm .. it has noticed someone
            float flies = 0;
            float alert = 0;

            // 0 .. 1: eats .. drinks, and the height of the water at its mouth over the ground under it (m for scale 1)
            float drinks = 0;
            float water = 0;

            // breaths so far, and 0 .. 1 how much it is out of breath
            float breath = 0;
            float effort = 0;

            // m for scale 1, that the ground under each foot lies above the plane under the body: left, right, in front first
            std::array<float, 4> floors = {};

            // m for scale 1, the same under its mouth while it grazes
            float turf = 0;
        };

        /** Turns and moves the points of a bone from their place at rest. */
        struct Move {
            glm::mat3 turn = glm::mat3(1.0f);
            glm::vec3 shift = {};

            [[nodiscard]] glm::vec3 operator()(const glm::vec3 &p) const { return turn * p + shift; }

            [[nodiscard]] Move operator*(const Move &first) const { return {turn * first.turn, turn * first.shift + shift}; }

            /** A turn about a point. */
            static Move about(const glm::vec3 &pivot, const glm::mat3 &turn) { return {turn, pivot - turn * pivot}; }
        };
        using Pose = std::array<Move, BONES>;

        /** What the legs had to do, for the tests: in rad and m. */
        struct Strain {
            // the farthest any foot stays from where it should be
            float missed = 0;

            // how near an elbow or a knee comes to the ground
            float lowest = 9;

            // rad, how far a shank leans back
            float shank = 0;

            // how far each joint is bent against its rest (> 0: closed): elbow, wrist, stifle, hock
            std::array<float, 4> least = {9, 9, 9, 9};
            std::array<float, 4> most = {-9, -9, -9, -9};
        };

        /** A thick line. */
        struct Capsule {
            glm::vec3 from;
            glm::vec3 to;
            float radius;
        };

        // trunk, neck, head and three pieces of each leg
        static constexpr size_t CAPSULES = 17;

    private:
        /** The bones of a leg from the side (z, y), at rest. */
        struct Limb {
            const LegPlan *plan;
            std::array<glm::vec2, 6> rest = {};
            std::array<float, 5> leans = {};
            std::array<float, 5> lengths = {};

            // of joints; the bones from first up to solved are bent, the ones after them hang on the foot
            int32_t count = 0;
            int32_t first = 0;
            int32_t solved = 0;

            // m, from the first joint to the heel, still a little bent
            float longest = 0;
        };
        const MammalPlan &plan;
        std::array<Limb, 2> limbs = {};

        /** How a neck that is too short gets to the ground on a slope. */
        struct Grazing {
            // m that the chest sinks
            float kneels = 0;

            // m, where the mouth is then: toward the head
            float ahead = 0;
        };

        // steeper than that they do not graze, up or down
        static constexpr float STEEPEST = 0.9f;

        // for slopes from -STEEPEST to STEEPEST
        std::array<Grazing, 13> grazing = {};
        bool reaches = false;

        /** Where a foot is. */
        struct Foot {
            glm::vec2 at;

            // rad, of the hoof against the ground, and 0 .. 1 how much the wrist folds
            float tilt;
            float fold;

            // m, State::floors
            float floor = 0;
        };

    public:
        explicit MammalRig(const MammalPlan &plan);

        [[nodiscard]] Pose pose(const State &state, Strain *strain = nullptr) const;

        /** The one of a kind, for everybody. */
        [[nodiscard]] static const MammalRig &of(Mammal mammal);

        /** How far the eyes are closed, 0 .. 1. */
        [[nodiscard]] static float lidsOf(const State &state);

        /** m from the middle of the body toward the head, where the mouth of one that grazes on a slope is. */
        [[nodiscard]] float mouthAt(const float slope) const { return grazingAt(slope).ahead; }

        /** Whether the mouth reaches water beside the feet. */
        [[nodiscard]] bool drinksStanding() const { return reaches; }

        /** 0 .. 1, how far a trunk is at the mouth instead of at the ground or in the water. eats, drinks, time, luck: as in State */
        [[nodiscard]] static float trunkLifted(float eats, float drinks, float time, float luck);

        /** Between two of the gaits of the plan. */
        [[nodiscard]] static GaitPlan gaitAt(const MammalPlan &plan, float speed);

        /** Where a foot comes down, from the middle of the body: to the left and toward the head (m). */
        [[nodiscard]] static glm::vec2 landing(const MammalPlan &plan, const GaitPlan &gait, size_t leg);

        /** Where the feet are now, from the middle of the body: to the left and toward the head (m for scale 1). */
        [[nodiscard]] std::array<glm::vec2, 4> footing(const State &state) const;

        /** The body as it stands, roughly, as for its shadow. */
        [[nodiscard]] std::array<Capsule, CAPSULES> outline(const Pose &pose) const;

    private:
        [[nodiscard]] static Limb limbOf(const LegPlan &legs, bool hind);

        /** Ends of the bones of a limb with its joint bent by so much, before it is aimed; bent: their directions */
        [[nodiscard]] static glm::vec2 reached(const Limb &limb, bool hind, float bend, float fold, std::array<float, 4> &bent);

        /** Where the heel is for a foot; turned: of the bones that hang on the foot (rad) */
        [[nodiscard]] static glm::vec2 heelAt(const Limb &limb, const Foot &foot, float slope, std::array<float, 5> &turned);

        /** Move of the shoulder blade that glides over the ribs with its foot. */
        [[nodiscard]] Move bladeOf(const Move &chest, const Foot &foot, bool right) const;

        /** m that a leg is too short for its foot. */
        [[nodiscard]] float lacking(size_t leg, const Move &body, const Foot &foot, float slope) const;

        /** 0 .. 1: stands .. all of the gait. speed: State::speed */
        [[nodiscard]] static float movingAt(float speed);

        [[nodiscard]] Foot footAt(const GaitPlan &gait, float moving, float phase, size_t leg) const;

        /** Bends a leg so that it ends at the foot. body: move of the bone it hangs on */
        void bendLeg(size_t leg, const Move &body, const Foot &foot, float slope, Pose &pose, Strain *strain) const;

        void bendNeck(const State &state, float moving, float running, Pose &pose) const;

        [[nodiscard]] Grazing grazingAt(float slope) const;

        /** How far down the neck goes for the mouth to be at a height over ground that rises with a slope (m). chest: its bone as it stands */
        [[nodiscard]] float neckDown(const Move &chest, float height, float slope = 0.0f) const;

        /** Angles of the neck, its upper half and the head for a head that is so far down. */
        [[nodiscard]] glm::vec3 neckAngles(float down) const;
    };
} // namespace merutilm::biome
