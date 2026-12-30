//
// Created by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <array>
#include <cstdint>
#include <vector>
#include "Synthesis.hpp"

namespace merutilm::biome::audio {

    /** What tells the variants of a type apart, each -1 .. 1. */
    struct Character {
        float pitch = 0;
        float colour = 0;
        float rhythm = 0;
    };

    /** How a kind of animal calls. */
    struct Call {
        // Hz, and how far it differs from animal to animal
        float pitch = 440;
        float spread = 0.1f;

        // s of a note and of the silence after it, and how many of them
        float note = 0.5f;
        float pause = 0.1f;
        uint32_t least = 1;
        uint32_t most = 1;

        // octaves: from the beginning to the end of a note, and up to its middle
        float glide = 0;
        float arch = 0;

        // octaves by which the voice breaks in the middle of a note, and pitch of every second note
        float breaks = 0;
        float interval = 1;

        // 0: a pure tone .. 1: the hard pulses of vocal folds
        float edge = 1;

        // 0: a steady voice .. 1: folds that swing without order
        float rough = 0.2f;

        // of the voice and of the air that rushes through the throat
        float voiced = 1;
        float breath = 0.2f;

        // how often per s and how much something in the throat flaps
        float flutter = 0;
        float depth = 0;

        // cm from the folds to the lips, and the share by which it gets longer during a note
        float tract = 17;
        float stretch = 0;

        // how far the mouth opens in a note, 0 .. 1
        float open = 0.5f;

        // s until a note is loud, and how fast it dies away within its length
        float attack = 0.03f;
        float decay = 0.5f;
        float loudness = 0.4f;

        // m, at this distance it has half its loudness
        float carry = 30;
    };

    /**
     * The voice of one animal: pulses of its vocal folds and rushing air through the resonances of throat and mouth, which move
     * while it calls. No two notes, no two pulses are alike.
     */
    class Throat {
    public:
        struct Note {
            // s
            float start;
            float length;

            // of the pitch, of the loudness and of the shape of the note
            float pitch;
            float level;
            float glide;
            float arch;
            float open;
        };

    private:
        static constexpr size_t RESONANCES = 5;
        Call call = {};
        std::vector<Note> notes = {};
        size_t current = 0;

        // what the way to the listener leaves
        float left = 1;

        // of the pulse
        float phase = 0;
        float pulse = 1;
        float period = 1;
        float chaos = 0.37f;
        bool odd = false;

        // the folds never hold a pitch exactly
        Glide drift = {};
        float driftTarget = 0;
        float driftPause = 0;
        float flap = 0;
        float flapDepth = 0;
        float smoothed = 0;
        std::array<Filter, RESONANCES> resonances = {};
        std::array<float, RESONANCES> weights = {};
        Filter hiss = {};
        Filter air = {};
        int32_t untilTuned = 0;

    public:
        Throat() = default;

        /** form: decides on the notes; size: 1 as large as its kind; distance: m to the listener */
        Throat(const Call &call, const Character &character, Noise &form, float size, float distance);

        /** s, of the whole call */
        [[nodiscard]] float duration() const { return notes.empty() ? 0.0f : notes.back().start + notes.back().length; }

        [[nodiscard]] const std::vector<Note> &getNotes() const { return notes; }

        /** Next sample; age: s since the beginning. */
        float sample(float age, Noise &noise);

    private:
        /** Flow through the folds, or a tone; effort: 0 .. 1 */
        float folds(float frequency, float effort, Noise &noise);

        /** Moves the resonances. within: 0 .. 1 in the note */
        void tune(const Note &note, float within);
    };
} // namespace merutilm::biome::audio
