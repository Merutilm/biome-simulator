//
// Created by Claude Opus 5.6 on 2027-01-01.
//

#include "FloodHistory.hpp"

#include <algorithm>
#include <cmath>
#include "../terrain/Density.hpp"

namespace merutilm::biome {

    namespace {
        /** Place of a sample in the rings of a corner. */
        size_t slotOf(const int64_t sample, const uint32_t size) { return static_cast<size_t>((sample % size + size) % size); }
    } // namespace

    void FloodHistory::reset() {
        chosen.clear();
        corners.clear();
        coming.clear();
    }

    void FloodHistory::update(const double time, const uint32_t worldSeed, const Choice choice, const glm::vec2 xz) {
        if (worldSeed != seed) {
            corners.clear();
            coming.clear();
            seed = worldSeed;
        }
        if (chosen.empty()) chosen.push_back({.since = -1e18, .weather = choice});
        if (chosen.back().weather != choice) chosen.push_back({.since = time, .weather = choice});

        // those that ended before the oldest sample
        const double oldest = time - SAMPLES * STEP;
        while (chosen.size() > 1 && chosen[1].since < oldest) chosen.erase(chosen.begin());

        constexpr int32_t SIDE = calc::FloodField::SIDE;
        const auto newest = static_cast<int64_t>(std::floor(time / STEP));
        const glm::ivec2 first = glm::ivec2(glm::floor(xz / calc::FloodField::CELL)) - (SIDE / 2 - 1);
        const bool moved = corners.empty() || corners.front().place != first;
        if (moved && (coming.empty() || coming.front().place != first)) {
            // a clock that was set back knows nothing of what it has not lived through yet
            coming.assign(CORNERS, {});
            for (uint32_t i = 0; i < CORNERS; ++i) {
                coming[i].place = first + glm::ivec2(i % SIDE, i / SIDE);
                const auto known = std::ranges::find(corners, coming[i].place, &Corner::place);
                if (known != corners.end()) coming[i] = *known;
            }
        }
        if (moved) {
            // a new corner takes some 0.1 ms: one per frame, but all at once after a teleport
            const glm::ivec2 way = corners.empty() ? glm::ivec2(SIDE) : glm::abs(corners.front().place - first);
            uint32_t left = std::max(way.x, way.y) > 1 ? CORNERS : 1;
            for (Corner &corner: coming) {
                if (corner.known || left == 0) continue;
                bringForward(corner, newest);
                --left;
            }
            if (std::ranges::all_of(coming, &Corner::known)) {
                corners = std::move(coming);
                coming.clear();
            }
        }
        const double since = time - static_cast<double>(newest) * STEP;
        const Weights weights = weightsAt(since);
        for (uint32_t i = 0; i < corners.size(); ++i) {
            bringForward(corners[i], newest);
            field.corners[i] = stateOf(corners[i], since, weights);
        }
        field.first = corners.front().place;
    }

    float FloodHistory::weightOf(const float age) {
        // s until half of the rain has run down the hills, and until most of it has gone down the river
        constexpr float GATHERS = 80.0f, RUNS_OFF = 480.0f;
        constexpr float OLDEST = GATHERED * static_cast<float>(STEP);
        if (age <= 0.0f || age >= OLDEST) return 0.0f;
        return (1.0f - std::exp(-age / GATHERS)) * std::exp(-age / RUNS_OFF) * (1.0f - age / OLDEST);
    }

    FloodHistory::Weights FloodHistory::weightsAt(const double newest) {
        Weights weights;
        for (uint32_t i = 0; i < GATHERED; ++i) {
            weights.shares[i] = weightOf(static_cast<float>(newest + i * STEP));
            weights.sum += weights.shares[i];
        }
        return weights;
    }

    float FloodHistory::filled(const float share) {
        constexpr float FILLS = 2.5f;
        return (1.0f - std::exp(-FILLS * share)) / (1.0f - std::exp(-FILLS));
    }

    float FloodHistory::after(const float water, const double lasted, const double seconds) {
        const auto newest = static_cast<int64_t>(std::floor(seconds / STEP));
        const Weights weights = weightsAt(seconds - static_cast<double>(newest) * STEP);
        float sum = 0;
        for (uint32_t i = 0; i < GATHERED; ++i) {
            const double then = static_cast<double>(newest - i) * STEP;
            if (then >= 0.0 && then < lasted) sum += weights.shares[i] * water;
        }
        return filled(sum / weights.sum);
    }

    FloodHistory::Choice FloodHistory::choiceAt(const double time) const {
        const auto later = std::ranges::find_if(chosen, [time](const Chosen &weather) { return weather.since > time; });
        return later == chosen.begin() ? chosen.front().weather : std::prev(later)->weather;
    }

    void FloodHistory::bringForward(Corner &corner, const int64_t newest) const {
        // also when the clock was set back
        if (!corner.known || newest < corner.newest || newest - corner.newest > SAMPLES) {
            corner.newest = newest - SAMPLES;
            corner.humidity = calc::climate_humidity(glm::vec2(corner.place) * calc::FloodField::CELL, seed);
            corner.known = true;
        }
        const glm::vec2 xz = glm::vec2(corner.place) * calc::FloodField::CELL;
        static const Weights SAMPLED = weightsAt(0.0);
        while (corner.newest < newest) {
            const int64_t sample = ++corner.newest;
            const double then = static_cast<double>(sample) * STEP;
            const float level = WeatherCycle::levelAt(xz, then, seed, choiceAt(then), corner.humidity);
            const size_t slot = slotOf(sample, SAMPLES);
            corner.rain[slot] = waterOf(level, WeatherCycle::rainAt(xz, corner.humidity, static_cast<float>(then), seed, level));
            corner.flood[slot] = floodOf(corner, sample, SAMPLED);
        }
    }

    float FloodHistory::floodOf(const Corner &corner, const int64_t sample, const Weights &weights) {
        float sum = 0;
        for (uint32_t i = 0; i < GATHERED; ++i) sum += weights.shares[i] * corner.rain[slotOf(sample - i, SAMPLES)];
        return filled(sum / weights.sum);
    }

    glm::vec2 FloodHistory::stateOf(const Corner &corner, const double since, const Weights &weights) {
        const float now = floodOf(corner, corner.newest, weights);
        float highest = now;
        for (uint32_t i = 0; i < WET; ++i) highest = std::max(highest, corner.flood[slotOf(corner.newest - i, SAMPLES)]);

        // between the last of them and the one that has just become too old
        const float last = corner.flood[slotOf(corner.newest - WET + 1, SAMPLES)], older = corner.flood[slotOf(corner.newest - WET, SAMPLES)];
        return {now, std::max(highest, glm::mix(older, last, static_cast<float>(since / STEP)))};
    }
} // namespace merutilm::biome
