//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <array>
#include <mutex>
#include <span>
#include <vector>
#include "Synthesis.hpp"
#include "app/Footsteps.hpp"

namespace merutilm::biome::audio {

    /** A sound from one side. */
    struct Source {
        // 0 .. 1
        float strength = 0;

        // -1 left .. 1 right
        float pan = 0;
    };

    /** What sounds all the time around the listener; all 0 .. 1. */
    struct SoundState {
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
    };

    /** Something that sounds once. */
    struct SoundEvent {
        enum class Kind : uint32_t { THUNDER, STEP, SONG, HONK, GULL, EAGLE };
        Kind kind = Kind::STEP;

        // m; thunder: also decides how dull it is
        float distance = 0;
        float pan = 0;
        float strength = 1;

        // no two sound alike
        uint32_t dice = 1;
        Ground ground = Ground::GRASS;
    };

    /**
     * All the sounds of the world, computed from noise and sines; nothing is recorded. set and play may be called from another
     * thread than render.
     */
    class SoundScape {
        /** An event while it sounds. */
        struct Voice {
            SoundEvent event;
            Noise noise;
            Filter filter = {};
            Filter second = {};

            // s
            float age = 0;
            float duration = 1;

            // cycles
            float phase = 0;

            // thunder: start and weight of its claps; songs: pitch (Hz) and bend of the notes
            std::array<float, 10> starts = {};
            std::array<float, 10> weights = {};
            int parts = 0;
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
        };

        static constexpr size_t MAX_VOICES = 28;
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

    public:
        void set(const SoundState &state);

        void play(const SoundEvent &event);

        /** Fills left and right samples in turn, -1 .. 1. */
        void render(std::span<float> interleaved);

    private:
        /** Some ms, for which the strengths and the filters stay as they are. */
        void renderBlock(std::span<float> interleaved);

        void tune(float dt);

        /** wave: how loud the surf is at this moment; left: which ear */
        float ambience(Ear &ear, bool left, float wave);

        [[nodiscard]] Voice begin(const SoundEvent &event);

        /** Next sample of a voice. */
        static float sound(Voice &voice);

        static float thunder(Voice &voice);

        static float step(Voice &voice);

        static float call(Voice &voice);
    };
} // namespace merutilm::biome::audio
