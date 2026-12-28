//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

/** Building blocks of the sounds: noise, filters and echoes, one sample at a time. */
namespace merutilm::biome::audio {

    inline constexpr float SAMPLE_RATE = 48000.0f;
    inline constexpr float TWO_PI = 6.2831853f;

    /** White noise and random numbers. */
    class Noise {
        uint32_t state;

    public:
        explicit Noise(const uint32_t seed) : state(seed | 1u) {}

        /** 0 .. 1 */
        float share() {
            state ^= state << 13u;
            state ^= state >> 17u;
            state ^= state << 5u;
            return static_cast<float>(state >> 8u) / 16777216.0f;
        }

        /** -1 .. 1 */
        float sample() { return 2.0f * share() - 1.0f; }

        float between(const float low, const float high) { return low + (high - low) * share(); }

        /** Whether an event that happens so many times per second on average happens in this sample. */
        bool happens(const float perSecond) { return share() * SAMPLE_RATE < perSecond; }
    };

    /** State variable filter (Zavalishin's topology): low, band and high pass at once; stays stable while it is retuned. */
    class Filter {
        float g = 0.1f;
        float k = 1.4f;
        float a = 0.5f;
        float first = 0;
        float second = 0;

    public:
        float low = 0;

        // 1 at its frequency
        float band = 0;
        float high = 0;

        void tune(const float frequency, const float quality) {
            g = std::tan(3.14159265f * std::fmin(frequency, 0.45f * SAMPLE_RATE) / SAMPLE_RATE);
            k = 1.0f / quality;
            a = 1.0f / (1.0f + g * (g + k));
        }

        void feed(const float x) {
            high = (x - (g + k) * first - second) * a;
            const float middle = g * high + first;
            first = g * high + middle;
            low = g * middle + second;
            second = g * middle + low;
            band = k * middle;
        }
    };

    /** A value that follows its target within some time. */
    struct Glide {
        float value = 0;

        float toward(const float target, const float dt, const float seconds) {
            value += (target - value) * (1.0f - std::exp(-dt / seconds));
            return value;
        }
    };

    /** The echoes of a large room for one ear (Schroeder): parallel combs, then all-passes. */
    class Echo {
        struct Line {
            std::vector<float> samples;
            size_t at = 0;
            float damped = 0;
        };
        std::array<Line, 4> combs = {};
        std::array<Line, 2> passes = {};

    public:
        /** spread: samples that make this ear differ from the other one */
        explicit Echo(const size_t spread) {
            constexpr std::array<size_t, 4> COMBS = {1687, 1601, 2053, 2251};
            constexpr std::array<size_t, 2> PASSES = {347, 113};
            for (size_t i = 0; i < combs.size(); ++i) combs[i].samples.resize(COMBS[i] + spread);
            for (size_t i = 0; i < passes.size(); ++i) passes[i].samples.resize(PASSES[i] + spread);
        }

        float feed(const float x) {
            constexpr float DECAY = 0.86f, DAMPING = 0.35f;
            float sum = 0;
            for (Line &line: combs) {
                float &slot = line.samples[line.at];
                sum += slot;
                line.damped += (slot - line.damped) * (1.0f - DAMPING);
                slot = x + line.damped * DECAY;
                line.at = (line.at + 1) % line.samples.size();
            }
            sum *= 0.25f;
            for (Line &line: passes) {
                float &slot = line.samples[line.at];
                const float out = slot - 0.5f * sum;
                slot = sum + 0.5f * out;
                sum = out;
                line.at = (line.at + 1) % line.samples.size();
            }
            return sum;
        }
    };
} // namespace merutilm::biome::audio
