//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <filesystem>
#include <future>
#include <glm/glm.hpp>
#include <memory>
#include <optional>
#include <random>
#include <vector>
#include "Footsteps.hpp"
#include "Lightning.hpp"
#include "audio/AudioOutput.hpp"
#include "audio/SoundScape.hpp"
#include "terrain/BiomeTable.hpp"
#include "wildlife/Wildlife.hpp"

namespace merutilm::biome {

    /** Decides what the listener hears: from the land around, the weather, the steps, the animals and the lightning. */
    class SoundDirector {
    public:
        struct Listener {
            glm::dvec3 at = {};

            // rad, FlyCamera::yaw
            float yaw = 0;

            // m/s
            float speed = 0;

            // m of rock above, <= 0 in the open
            float depth = 0;

            // m between the listener and the ground
            float height = 0;
            float sun = 1;
            bool underwater = false;

            // 0 .. 1, see SimSettings::Sound
            float volume = 0;
        };

        struct Weather {
            // WeatherCycle
            float level = 0;
            float sea = 0;

            // Breakers::getClock
            float waves = 0;

            // 0 .. 1, how high the rivers stand: FloodField
            float flood = 0;
        };

        /** What sounds on the land around a point. The directions are horizontal and point there, their length is the strength. */
        struct Survey {
            glm::vec2 surf = {};
            glm::vec2 river = {};
            glm::vec2 fall = {};

            // 0 .. 1, how much there is for the wind to move
            float leaves = 0;

            // 0 .. 1, grass for crickets
            float meadow = 0;

            // deg C and 0 .. 1
            float temperature = 0;
            float humidity = 0;
            Biome biome = Biome::OCEAN;
            glm::vec2 lava = {};

            // under the feet of the animals
            Ground ground = Ground::GRASS;
        };

    private:
        struct Rumble {
            double due;
            audio::SoundEvent event;
        };

        audio::SoundScape scape = {};
        audio::AudioOutput output{[this](const std::span<float> samples) { scape.render(samples); }};
        std::shared_ptr<const audio::Recordings> recordings = std::make_shared<audio::Recordings>();
        std::future<audio::Recordings> reading = {};
        std::minstd_rand random{31u};

        // where the listener was in the last frame
        glm::dvec3 ear = {};
        Survey survey = {};
        std::future<Survey> pending = {};
        float surveyPause = 0;
        std::vector<Rumble> rumbles = {};
        double lastStrike = -1;

        // s in which no other bird may sing or call
        float birdPause = 4;

        // s until the next step of an animal may be heard: a herd would drown everything else
        float hoofPause = 0;
        bool wasUnderwater = false;
        bool leftFoot = false;

        // of the shoes: 1 in the water, then they dry
        float soaked = 0;

    public:
        SoundDirector() = default;

        /** The thread of the output ends before the sounds do. */
        ~SoundDirector() = default;

        SoundDirector(const SoundDirector &) = delete;
        SoundDirector &operator=(const SoundDirector &) = delete;
        SoundDirector(SoundDirector &&) = delete;
        SoundDirector &operator=(SoundDirector &&) = delete;

        /** Reads the recordings below a folder in the background. Until they are there, and without them, sounds are computed. */
        void load(const std::filesystem::path &folder);

        /**
         * Plays a sound at a place in the world. more: how strong, how large, on which ground; the rest of it is filled in here.
         * Animal calls and footsteps without a recording stay silent: the computed ones did not sound real.
         */
        void play(audio::SoundKey key, const glm::dvec3 &at, audio::SoundEvent more = {});

        /** Plays a sound at the listener. */
        void play(audio::SoundKey key, audio::SoundEvent more = {});

        /** Once per frame. time: s, scene time. */
        void update(float dt, double time, uint32_t seed, const Listener &listener, const Weather &weather, const Lightning &lightning,
                    const Wildlife &wildlife);

        /** Nothing is to be heard, as while loading. */
        void silence() { scape.set({}); }

        /** water: 0 .. 1, calc::water_underfoot */
        void step(const Footsteps::Step &step, Ground ground, float water);

        /** Some ms: in the background. */
        static Survey look(uint32_t seed, glm::vec2 xz);

    private:
        [[nodiscard]] float share() { return std::uniform_real_distribution(0.0f, 1.0f)(random); }

        void hearThunder(double time, const Listener &listener, const Lightning &lightning);

        /** Animals: those that are drawn, and others that stay hidden. */
        void hearAnimals(float dt, const Listener &listener, const Weather &weather, const Wildlife &wildlife);

        /** Steps and calls of the mammals that are drawn. */
        void hearHerds(float dt, const Listener &listener, const Herds &herds);

        /** What a mammal says, or nothing. */
        static std::optional<audio::SoundKey> voiceOf(Mammal mammal, bool alarm);

        /** Birds of the day; at most one of them at a time, with a long pause after it. */
        void hearBirds(float dt, const Listener &listener, float calm, const Wildlife &wildlife);

        /** Splashes, creaking trees, falling pebbles and cracking ice. */
        void hearThings(float dt, const Listener &listener, float wind);

        /** Whether something that happens every so many seconds on average happens in this frame. */
        [[nodiscard]] bool happens(const float dt, const float seconds) { return share() * seconds < dt; }

        /** Every sound that happens once goes through here. */
        void send(const audio::SoundEvent &event);

        /** Plays a sound from a random side, some m away. */
        void somewhere(audio::SoundKey key, float nearest, float farthest);
    };
} // namespace merutilm::biome
