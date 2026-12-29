//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#pragma once
#include <array>
#include "Synthesis.hpp"
#include "Throat.hpp"
#include "app/Footsteps.hpp"

namespace merutilm::biome::audio {

    /**
     * One step of a foot: its parts meet the ground one after the other, each with a dull blow and with rubbing, and what lies on
     * the ground breaks piece by piece under the weight.
     */
    class Tread {
    public:
        /** Boot: heel, then ball. Hoof: two hard claws. Pad: the weight rolls over soft skin. */
        enum class Foot : uint32_t { BOOT, HOOF, PAD };

        /** What a ground does under a foot. */
        struct Floor {
            // Hz and quality of the rubbing, and how loud it is
            float frequency;
            float quality;
            float rub;

            // pieces that break per s under the full weight, their lowest and highest Hz, how long they ring, how loud they are
            float pieces;
            float lowest;
            float highest;
            float ring;
            float crackle;

            // 0: gives way under the foot .. 1: hard rock
            float hardness;

            // the pieces are bubbles: their pitch rises
            bool wet = false;
        };

    private:
        /** A part of the foot on the ground. */
        struct Contact {
            // s
            float start = 0;
            float length = 0;
            float force = 0;

            // Hz of the blow
            float pitch = 100;
        };

        /** A piece that breaks. */
        struct Piece {
            Filter filter = {};
            float frequency = 1000;
            float age = 1;
        };
        Floor floor = {};
        std::array<Contact, 3> contacts = {};
        int count = 0;
        float length = 0;
        float loudness = 0;

        // of the blow against the rubbing
        float blow = 0;

        // how fast the blow fades (s)
        float fade = 0.03f;
        Filter rubbing = {};

        // the grip of the sole, a slow noise around 0.5
        float uneven = 0.5f;
        std::array<Piece, 4> pieces = {};
        size_t next = 0;

        // cycles of the blow
        float phase = 0;

    public:
        Tread() = default;

        /** form: the numbers that make this step differ from the others; size: 1 as the foot of a deer; distance: m */
        Tread(Foot foot, Ground ground, const Character &character, Noise &form, float size, float distance);

        /** s */
        [[nodiscard]] float duration() const { return length; }

        /** The sound age s after the foot came down; to be called for each sample in turn. */
        float sample(float age, Noise &noise);

    private:
        /** Lets the next piece break under a pressure of 0 .. 1. */
        void crack(float pressure, Noise &noise);

        static Floor floorOf(Ground ground);
    };
} // namespace merutilm::biome::audio
