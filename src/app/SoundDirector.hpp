//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <future>
#include <glm/glm.hpp>
#include <random>
#include <vector>
#include "Footsteps.hpp"
#include "Lightning.hpp"
#include "audio/AudioOutput.hpp"
#include "audio/SoundScape.hpp"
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
        };

    private:
        struct Rumble {
            double due;
            audio::SoundEvent event;
        };
        audio::SoundScape scape = {};
        audio::AudioOutput output{[this](const std::span<float> samples) { scape.render(samples); }};
        std::minstd_rand random{31u};
        Survey survey = {};
        std::future<Survey> pending = {};
        float surveyPause = 0;
        std::vector<Rumble> rumbles = {};
        double lastStrike = -1;

        // s until the next song or call
        float songPause = 2;
        float callPause = 1;

    public:
        SoundDirector() = default;

        /** The thread of the output ends before the sounds do. */
        ~SoundDirector() = default;

        SoundDirector(const SoundDirector &) = delete;
        SoundDirector &operator=(const SoundDirector &) = delete;
        SoundDirector(SoundDirector &&) = delete;
        SoundDirector &operator=(SoundDirector &&) = delete;

        /** Once per frame. time: s, scene time. */
        void update(float dt, double time, uint32_t seed, const Listener &listener, const Weather &weather, const Lightning &lightning,
                    const Wildlife &wildlife);

        /** Nothing is to be heard, as while loading. */
        void silence() { scape.set({}); }

        void step(const Footsteps::Step &step, Ground ground);

        /** Some ms: in the background. */
        static Survey look(uint32_t seed, glm::vec2 xz);

    private:
        [[nodiscard]] float share() { return std::uniform_real_distribution(0.0f, 1.0f)(random); }

        /** -1 .. 1: how far to the right a horizontal direction lies. */
        static float panOf(glm::vec2 direction, float yaw);

        void hearThunder(double time, const Listener &listener, const Lightning &lightning);

        void hearAnimals(float dt, const Listener &listener, const Weather &weather, const Wildlife &wildlife);
    };
} // namespace merutilm::biome
