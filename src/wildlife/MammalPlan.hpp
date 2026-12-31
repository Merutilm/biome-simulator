//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#pragma once
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <string_view>
#include <vector>
#include "FleshField.hpp"

namespace merutilm::biome {

    enum class Mammal : uint8_t { DEER, REINDEER, ANTELOPE, HARE, BOAR, WOLF, BEAR, IBEX, ELEPHANT, GIRAFFE, CAMEL };
    inline constexpr size_t MAMMALS = static_cast<size_t>(Mammal::CAMEL) + 1;

    /** A leg of the left side, at rest. */
    struct LegPlan {
        struct Joint {
            glm::vec3 at;
            float wide;
            float high;

            // the same halfway to the next joint; 0: in between
            glm::vec2 middle = {};
        };

        // fore: top of the shoulder blade, shoulder, elbow, wrist, fetlock, toe; hind: hip, stifle, hock, fetlock, toe
        std::vector<Joint> joints;

        // whole hand or foot on the ground, as of a bear
        bool flat = false;

        // rad, how far the wrist folds in a step
        float fold = 1.1f;

        // m, half the width and the length of the hoof or the paw
        glm::vec2 sole = {0.03f, 0.08f};
    };

    /** How a mammal moves at a speed; between two of them it changes smoothly. */
    struct GaitPlan {
        // m/s
        float speed;

        // m of a whole cycle, and the share of it a foot stands on the ground
        float stride;
        float duty;

        // m, of the feet
        float lift;

        // when in the cycle each foot comes down: left fore, right fore, left hind, right hind
        std::array<float, 4> starts;

        // m the body goes up and down, how often per cycle, and when (cycles) it is highest
        float bounce = 0.01f;
        float bounces = 2;
        float highest = 0;

        // rad, how far the back bends and stretches, and the body rocks
        float bend = 0;
        float rock = 0;

        // m the hips are carried higher than at rest, as of a hare in a leap
        float rise = 0;

        // m the hind feet work farther behind than they stand at rest
        float behind = 0;

        // m the body leans over the feet that carry it
        float sway = 0;
    };

    /** Horn, tusk or antler: a tube along a line, on both sides when it does not lie in the middle. */
    struct SpikePlan {
        std::vector<glm::vec3> line;

        // m, at its root and near its end
        float thick;
        float thin;

        // rings around a horn, and how far (share of its thickness) they stand out
        int32_t rings = 0;
        float swell = 0.10f;
        enum class Wearer : uint8_t { BOTH, MALES, FEMALES } wearer = Wearer::MALES;

        // on the left side only
        bool oneSided = false;

        // ends flat as a snout instead of round
        bool flatEnd = false;

        // too small for the coarser bodies
        bool fine = false;

        // grows out of a knob of the skull
        bool base = false;
        glm::vec3 colour = {0.16f, 0.12f, 0.08f};
        glm::vec3 tip = {0.40f, 0.34f, 0.26f};
        Bone bone = Bone::HEAD;

        // a flat one (the shovel of a reindeer): its thickness as a share of its width
        float flat = 1;
    };

    struct EarPlan {
        glm::vec3 root;
        glm::vec3 tip;

        // m; below 0 it is made of flesh like the rest of the head
        float wide;

        // where the opening looks
        glm::vec3 open = {0.5f, 0.0f, 1.0f};
        glm::vec3 inside = {0.30f, 0.20f, 0.16f};

        // 0 pointed .. 1 round
        float round = 0;

        // its root swells out of the head
        bool base = false;

        // a sheet instead of a leaf, as of an elephant: from the top of its root over the free edge to the bottom, and back up along the root
        std::vector<glm::vec3> outline = {};
    };

    /** A soft patch of colour on both sides. */
    struct PaintPlan {
        glm::vec3 at;
        glm::vec3 reach;
        glm::vec3 colour;
        float strength = 1;
    };

    struct CoatPlan {
        glm::vec3 back;
        glm::vec3 belly;

        // how far down (share of the height of the trunk) the colour of the belly begins
        float edge = 0.25f;
        glm::vec3 legs;
        std::vector<PaintPlan> paints = {};
        glm::vec3 hooves = {0.02f, 0.017f, 0.015f};

        // of the pixel shader: 0 fur, 1 patches of a giraffe, 2 wrinkled skin, 3 bristles, 4 wool
        uint32_t pattern = 0;
    };

    /** Where the head goes. */
    struct ReachPlan {
        // rad below the horizontal, of the face while eating from the ground
        float face = 1.1f;

        // rad the neck may go down, and by which share its upper half and the shoulders help
        float down = 2.0f;
        float top = 0.35f;

        // rad the neck rises above rest while it looks around, sinks while walking and stretches at full speed
        float alert = 0.10f;
        float walking = 0.15f;
        float running = 0.35f;

        // rad the tail rises when it runs
        float tail = 0.2f;

        // does not eat from the ground but from trees: rad the neck rises
        float browse = 0;
    };

    /** Its small movements when nothing happens; 0: it has none. */
    struct FidgetPlan {
        // flicks of the ears and blows with the tail at flies: how strong
        float ears = 1;
        float tail = 0;

        // how strongly it shakes its head now and then
        float shake = 1;

        // rad the tail goes up as soon as something alarms it
        float flag = 0;
    };

    /** Everything about the body of a mammal, in m for scale 1. x: to its left, y: up from the ground, z: toward the head. */
    struct MammalPlan {
        std::string_view name;

        // from the root of the tail to the poll; the bone carries what lies behind the node up to the next one
        std::vector<Flesh::Node> spine;

        // from the poll to the muzzle
        std::vector<Flesh::Node> head;
        std::vector<Flesh> muscles;
        std::vector<Flesh::Node> tail;

        // where the bones of the trunk, the neck and the head turn
        glm::vec3 pelvis;
        glm::vec3 loin;
        glm::vec3 chest;
        glm::vec3 neck;
        glm::vec3 neckTop;
        glm::vec3 poll;
        LegPlan fore;
        LegPlan hind;
        std::vector<SpikePlan> spikes;
        EarPlan ear;
        glm::vec3 eye;
        float eyeSize;
        glm::vec3 iris = {0.030f, 0.015f, 0.007f};

        // of the left side; 0: beside the tip of the muzzle, so far apart (share of its width)
        glm::vec3 nostril = {};
        float nostrilApart = 0.62f;

        // where its corner lies on the way from the poll to the muzzle
        float mouth = 0.62f;
        CoatPlan coat;
        ReachPlan reach;
        FidgetPlan fidgets = {};
        std::vector<GaitPlan> gaits;

        // m, the points of the skin lie apart before it is simplified
        float grain;

        // the trunk of an elephant, from its root to its tip; empty for the others
        std::vector<glm::vec3> trunk = {};

        // toes that part: 2 of a hoof, 4 of a paw, 0 a round foot
        uint32_t toes = 2;

        // how high they are, 1: as those of a deer
        float toeHigh = 1;
        [[nodiscard]] glm::vec3 muzzle() const { return head.back().at; }
    };

    const MammalPlan &planOf(Mammal mammal);
} // namespace merutilm::biome
