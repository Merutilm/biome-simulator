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
     * One step of a foot: its parts meet the ground one after the other, and the ground gives way under the weight in jerks: it
     * rubs and breaks into pieces. The blow itself is dull and faint.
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

            // pieces that break per s while it gives way, their lowest and highest Hz, how loud they are
            float pieces;
            float lowest;
            float highest;
            float crackle;

            // how often per s it gives way under the weight
            float jerks;

            // 0: gives way under the foot .. 1: hard rock
            float hardness;
        };

    private:
        /** A part of the foot on the ground. */
        struct Contact {
            // s
            float start = 0;
            float length = 0;
            float force = 0;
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

        Filter thud = {};

        // how much the ground gives way just now
        float giving = 0;

        // the last ones that broke
        std::array<Filter, 6> pieces = {};
        size_t next = 0;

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
