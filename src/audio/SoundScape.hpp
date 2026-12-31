//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <mutex>
#include <span>
#include <vector>
#include "Synthesis.hpp"
#include "Throat.hpp"
#include "app/Footsteps.hpp"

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
        enum class Kind : uint32_t {
            THUNDER, STEP, SONG, HONK, GULL, EAGLE, OWL, CUCKOO, CROW, DOVE, FROG, WOLF, DEER, BAT, WOODPECKER, SPLASH, CREAK, PEBBLES, ICE,

            // mammals: when startled, and to each other
            DEER_ROAR, REINDEER, ANTELOPE, ANTELOPE_ROAR, BOAR, BOAR_WOOF, GROWL, BEAR, IBEX, TRUMPET, RUMBLE, GIRAFFE, CAMEL,

            // hard and soft feet, and the sinews of a reindeer
            HOOF, PAD, CLICK, COUNT
        };
        Kind kind = Kind::STEP;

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

    /** Whether an animal makes this sound with its voice (or its beak), and not with its feet. */
    constexpr bool isCall(const SoundEvent::Kind kind) {
        using enum SoundEvent::Kind;
        return (kind >= SONG && kind <= WOODPECKER) || (kind >= DEER_ROAR && kind <= CAMEL);
    }

    /** Whether it is the sound of a foot, of the player or of an animal. */
    constexpr bool isFootstep(const SoundEvent::Kind kind) {
        using enum SoundEvent::Kind;
        return kind == STEP || kind == HOOF || kind == PAD || kind == CLICK;
    }

    /**
     * All the sounds of the world, computed from noise and sines; nothing is recorded. set and play may be called from another
     * thread than render.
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

        // variants of each type
        static constexpr uint32_t VARIANTS = 10;

        // steps of boots, hooves and paws on each ground are types of their own
        static constexpr size_t GROUNDS = static_cast<size_t>(Ground::WATER) + 1;
        static constexpr size_t EVENT_TYPES = static_cast<size_t>(SoundEvent::Kind::COUNT) + 3 * GROUNDS;

        /** The sounds that never stop have variants, too. */
        enum Layer : uint32_t { WIND, LEAVES, RAIN, SURF, RIVER, FALL, LAYERS };
        std::mutex mutex = {};
        SoundState wanted = {};
        std::vector<SoundEvent> arrived = {};

        // from here on only of the thread that renders
        SoundState now = {};
        std::vector<Voice> voices = {};
        std::array<Ear, 2> ears = {Ear{Noise(11u), Echo(0)}, Ear{Noise(977u), Echo(23)}};
        Noise dice{4711u};
        double time = 0;

        // of the wind, 0 .. 1
        Glide gust = {};
        float gustTarget = 0.5f;
        float gustPause = 0;
        float flutter = 0;

        // the variant each type had last, VARIANTS: none
        std::array<uint32_t, EVENT_TYPES> lastVariants = filled();

        // the layers move from one variant to another
        std::array<Character, LAYERS> layers = {};
        std::array<Character, LAYERS> layerTargets = {};
        std::array<float, LAYERS> layerPauses = {};

    public:
        void set(const SoundState &state);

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

        /** Number of what sounds alike, below EVENT_TYPES. */
        static uint32_t typeOf(const SoundEvent &event);

        static Sole soleOn(Ground ground);

        /** How the ground sounds under the foot of an event. */
        static Sole soleOf(const SoundEvent &event);

        /** Makes a step of its own, different from all others: pitch, length, grains, and when its parts meet the ground. */
        static void beginStep(Voice &voice);

        [[nodiscard]] Voice begin(const SoundEvent &event);

        /** Evenly spread: no two variants of a type share a pitch, a colour or a rhythm. */
        static Character characterOf(uint32_t type, uint32_t variant);

        static std::array<uint32_t, EVENT_TYPES> filled();

        /** Next sample of a voice. */
        static float sound(Voice &voice);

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
