//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <memory>
#include <mutex>
#include <span>
#include <vector>
#include "Recordings.hpp"
#include "SoundKey.hpp"
#include "Synthesis.hpp"
#include "Throat.hpp"

namespace merutilm::biome::audio {

    /** A sound from one side. */
    struct Source {
        // 0 .. 1
        float strength = 0;

        // horizontal direction in the world, shorter than 1: it comes from the other sides, too
        glm::vec2 way = {0, 0};
    };

    /** What sounds all the time around the listener; all 0 .. 1. */
    struct SoundState {
        // of the listener: world (x, z), and the horizontal direction to the right, of length 1
        glm::dvec2 at = {0, 0};
        glm::vec2 right = {1, 0};
        float volume = 0;
        float wind = 0;

        // trees and grass for the wind to move
        float leaves = 0;
        float rain = 0;
        Source surf = {};

        // of a storm
        float sea = 0;

        // breakers that have come to the shore, a whole number when one arrives, and s between two of them
        float waves = 0;
        float period = 7.5f;
        Source river = {};
        Source fall = {};
        float crickets = 0;
        float cave = 0;
        float underwater = 0;

        // sand or snow that the wind drives over the ground
        float grit = 0;
        float cicadas = 0;
        Source lava = {};
    };

    /** Something that sounds once. */
    struct SoundEvent {
        SoundKey key = SoundKey::STEP;

        // m; thunder: also decides how dull it is
        float distance = 0;

        // -1 left .. 1 right of the head, wherever it turns: the own feet
        float pan = 0;

        // world (x, z), and how much of the sound comes from there and not from everywhere, 0 .. 1. The listener may turn
        // and move while it lasts
        glm::dvec2 at = {0, 0};
        float aside = 0;
        float strength = 1;

        // no two sound alike
        uint32_t dice = 1;
        Ground ground = Ground::GRASS;

        // steps: 0 .. 1, water in and around the shoes
        float wet = 0;

        // of the animal, 1: as large as its kind; feet: 1 as those of a deer
        float size = 1;
    };

    /**
     * All the sounds of the world: recordings where there are some, everything else is computed from noise and sines. Only render
     * belongs to the thread of the output, the others may be called from another one.
     */
    class SoundScape {
        /** How a ground sounds under a foot. */
        struct Sole {
            // Hz and quality of the noise
            float frequency = 0;
            float quality = 1;
            float seconds = 0;

            // breaking crystals, twigs or bubbles per s, and their share of the sound
            float grains = 0;
            float grainShare = 0;

            // the dull blow
            float thump = 0;
            float loudness = 0;
        };

        /** A tiny bubble that rings for some ms, higher and higher. */
        struct Bubble {
            // s
            float age = 1;

            // Hz, and 1/s
            float pitch = 0;
            float damping = 1000;
            float strength = 0;
        };

        /** Mud and water between the sole and the ground, squeezed out and sucked back when the foot leaves. */
        struct Squish {
            // s
            float start = 0;
            float seconds = 0.1f;

            // Hz, at the beginning and at the end
            float from = 500;
            float to = 1200;

            // uneven: it sticks and gives way
            float lump = 0;
            float lumpTarget = 0;
            uint32_t samples = 0;
        };

        /** An event while it sounds. */
        struct Voice {
            SoundEvent event;
            Character character;
            Noise noise;
            Filter filter = {};
            Filter second = {};

            // of the left and the right ear, at the end of the last block
            std::array<float, 2> sides = {1, 1};

            // s
            float age = 0;
            float duration = 1;

            // cycles
            float phase = 0;

            // songs: s of a note, and notes of silence between two verses
            float pace = 0.115f;
            uint32_t rests = 1;

            // thunder: start and weight of its claps; songs: pitch (Hz) and bend of the notes
            std::array<float, 10> starts = {};
            std::array<float, 10> weights = {};
            uint32_t parts = 0;

            // steps: of this very step. It touches the ground in parts, see starts (s) and weights
            Sole sole = {};
            Squish squish = {};
            std::array<Bubble, 20> bubbles = {};
            uint32_t nextBubble = 0;
            Filter slap = {};
            Filter suck = {};

            // of animals that call
            Throat throat = {};

            // or a recording instead of all this: where it is, and how far it goes on with each sample (both in its samples)
            const Recording *recording = nullptr;
            double place = 0;
            double stride = 1;
        };

        /** The layers of one ear, so that the noise surrounds the listener. */
        struct Ear {
            Noise noise;
            Echo echo;
            // the low part of the noise: wind and falling water have few high notes
            Filter soft = {};
            Filter wind = {}, whistle = {}, leaves = {}, rain = {}, surf = {}, river = {}, fall = {}, water = {}, water2 = {};
            std::array<Filter, 3> drops = {};
            std::array<Filter, 3> bubbles = {};
            Filter drip = {};
            Filter grit = {}, cicadas = {}, lava = {}, plop = {};
        };

        static constexpr size_t MAX_VOICES = 28;

        // variants of each computed type
        static constexpr uint32_t VARIANTS = 10;

        /** The sounds that never stop have variants, too. */
        enum Layer : uint32_t { WIND, LEAVES, RAIN, SURF, RIVER, FALL, LAYERS };
        std::mutex mutex = {};
        SoundState wanted = {};
        std::vector<SoundEvent> arrived = {};
        std::shared_ptr<const Recordings> offered = {};

        // from here on only of the thread that renders
        SoundState now = {};
        std::shared_ptr<const Recordings> recordings = {};
        std::vector<Voice> voices = {};
        std::array<Ear, 2> ears = {Ear{Noise(11u), Echo(0)}, Ear{Noise(977u), Echo(23)}};
        Noise dice{4711u};
        double time = 0;

        // breakers so far, SoundState::waves
        double waves = 0;

        // of the wind, 0 .. 1
        Glide gust = {};
        float gustTarget = 0.5f;
        float gustPause = 0;
        float flutter = 0;

        // the variant or the take each type had last, NONE: it has not sounded yet
        static constexpr uint32_t NONE = UINT32_MAX;
        std::array<uint32_t, SOUND_TYPES> lastVariants = filled();

        // the layers move from one variant to another
        std::array<Character, LAYERS> layers = {};
        std::array<Character, LAYERS> layerTargets = {};
        std::array<float, LAYERS> layerPauses = {};

    public:
        void set(const SoundState &state);

        /** From now on they sound instead of the computed ones. */
        void setRecordings(std::shared_ptr<const Recordings> next);

        void play(const SoundEvent &event);

        /** Fills left and right samples in turn, -1 .. 1. */
        void render(std::span<float> interleaved);

    private:
        /** Some ms, for which the strengths and the filters stay as they are. */
        void renderBlock(std::span<float> interleaved);

        void tune(float dt);

        /** How much of an event each ear gets, the way the listener stands now. */
        [[nodiscard]] std::array<float, 2> sidesOf(const SoundEvent &event) const;

        /** wave: how loud the surf is at this moment; left: which ear */
        float ambience(Ear &ear, bool left, float wave);

        static Sole soleOn(Ground ground);

        /** How the ground sounds under the foot of an event. */
        static Sole soleOf(const SoundEvent &event);

        /** Makes a step of its own, different from all others: pitch, length, grains, and when its parts meet the ground. */
        static void beginStep(Voice &voice);

        [[nodiscard]] Voice begin(const SoundEvent &event);

        /** One of the takes, a little higher or lower than it was recorded. */
        [[nodiscard]] Voice beginRecorded(const SoundEvent &event, std::span<const Recording> takes);

        /** Which one of so many a type gets now: not that of the last time. */
        uint32_t nextVariant(uint32_t type, uint32_t count, uint32_t dice);

        /** Evenly spread: no two variants of a type share a pitch, a colour or a rhythm. */
        static Character characterOf(uint32_t type, uint32_t variant);

        static std::array<uint32_t, SOUND_TYPES> filled();

        /** Next sample of a voice. */
        static float sound(Voice &voice);

        static float recorded(Voice &voice);

        static float thunder(Voice &voice);

        static float step(Voice &voice);

        /** Adds the water to a step: how the wet sole claps and how the ground sucks at it. */
        static void beginWater(Voice &voice);

        /** The water of a step: a flat clap on every contact, a squelch as the foot leaves, and many tiny bubbles. */
        static float water(Voice &voice);

        /** A phrase of a songbird. */
        static float song(Voice &voice);

        /** Wood, water, stone and ice. */
        static float knock(Voice &voice);
    };
} // namespace merutilm::biome::audio
