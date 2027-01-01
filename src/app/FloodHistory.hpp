//
// Created by Claude Opus 5.6 on 2027-01-01.
//

#pragma once
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>
#include "../terrain/Flood.hpp"
#include "WeatherCycle.hpp"

namespace merutilm::biome {

    /**
     * How high the rivers around the camera stand: the rain of the last three quarters of an hour, which gathers in them and runs off. A
     * function of the place and the time alone, as the weather is: what fell before is evaluated again, so that a far place shows its flood at
     * once. Only a weather that the player has forced on the world is remembered with the time at which it was chosen.
     */
    class FloodHistory {
    public:
        // s between two samples of the rain, which lie at whole numbers of it, and how many of them still count
        static constexpr double STEP = 45.0;
        static constexpr uint32_t GATHERED = 60;

        // samples, for which ground that was under water stays wet
        static constexpr uint32_t WET = 33;

    private:
        static constexpr uint32_t SAMPLES = GATHERED + WET + 1;
        using Choice = WeatherCycle::Choice;

        /** A corner of the field. */
        struct Corner {
            glm::ivec2 place = {};
            float humidity = 0;

            // number of the newest sample; then all of them, each at its number modulo SAMPLES: the rain and the flood at its time
            int64_t newest = 0;
            bool known = false;
            std::array<float, SAMPLES> rain = {};
            std::array<float, SAMPLES> flood = {};
        };

        struct Chosen {
            double since = 0;
            Choice weather = Choice::CYCLE;
        };

        /** How much the rain of each of the last samples counts, the newest first. */
        struct Weights {
            std::array<float, GATHERED> shares = {};
            float sum = 0;
        };

        static constexpr uint32_t CORNERS = calc::FloodField::SIDE * calc::FloodField::SIDE;

        // the weathers of the last time, the last one is that of now
        std::vector<Chosen> chosen = {};
        std::vector<Corner> corners = {};

        // the corners around the next cell, one more with every frame
        std::vector<Corner> coming = {};
        uint32_t seed = 0;
        calc::FloodField field = {};

    public:
        [[nodiscard]] const calc::FloodField &getField() const { return field; }

        /** Once per frame. xz: of the camera */
        void update(double time, uint32_t worldSeed, Choice choice, glm::vec2 xz);

        /** Forgets what was chosen before: the weather of now has always been there. */
        void reset();

        /** 0 .. 1, water that the weather of a level brings to the rivers. rain: WeatherCycle::rainAt */
        static float waterOf(const float level, const float rain) { return 0.11f * rain + 0.89f * glm::smoothstep(0.55f, 1.0f, level); }

        /**
         * 0 .. 1 of the greatest flood, seconds after a weather that brings a share (waterOf) of water and lasted for some s has begun. Quick to
         * rise: half of it after three minutes of storm, and a quarter of an hour to sink to a quarter
         */
        static float after(float water, double lasted, double seconds);

    private:
        /** Share of the rain of an age (s) that is in the river now. 0 at both ends, so that no sample comes or goes with a step. */
        static float weightOf(float age);

        /** The river rises fast at first. share: of the water of an endless storm, 0 .. 1 */
        static float filled(float share);

        /** The weather that was chosen at a time. */
        [[nodiscard]] Choice choiceAt(double time) const;

        /** Takes the samples up to this one into a corner. */
        void bringForward(Corner &corner, int64_t newest) const;

        /** newest: age of the newest sample (s) */
        static Weights weightsAt(double newest);

        [[nodiscard]] static float floodOf(const Corner &corner, int64_t sample, const Weights &weights);

        /** x: now, y: the highest of the last time. since: s since the newest sample, weights: of then */
        [[nodiscard]] static glm::vec2 stateOf(const Corner &corner, double since, const Weights &weights);
    };
} // namespace merutilm::biome
