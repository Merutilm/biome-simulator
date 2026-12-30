//
// Created by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "Throat.hpp"

#include <algorithm>
#include <cstdint>

namespace merutilm::biome::audio {

    namespace {
        constexpr float DT = 1.0f / SAMPLE_RATE;

        // cm/s in warm air
        constexpr float SOUND = 35000.0f;

        // samples for which the resonances stay as they are
        constexpr uint32_t TUNED = 32;
    } // namespace

    Throat::Throat(const Call &call, const Character &character, Noise &form, const float size, const float distance) : call(call) {
        this->call.pitch *= (1.0f + 1.4f * call.spread * character.pitch) / size;
        this->call.tract *= std::exp2(0.16f * character.colour) * std::sqrt(size);
        this->call.rough = std::min(call.rough * std::exp2(0.6f * character.colour), 1.0f);
        const uint32_t count = call.least + static_cast<uint32_t>(form.share() * static_cast<float>(call.most - call.least + 1));
        const float pace = std::exp2(0.35f * character.rhythm);

        // the breath runs out: a call begins short, swells and fades; where its strongest note is differs
        const float strongest = form.between(0.0f, 0.55f) * static_cast<float>(count);
        float at = 0;
        for (uint32_t i = 0; i < count; ++i) {
            const float off = (static_cast<float>(i) - strongest) / static_cast<float>(count + 1), effort = 1.0f - 0.7f * std::abs(off);
            const float length = call.note * pace * effort * form.between(0.70f, 1.35f);
            notes.push_back({.start = at,
                             .length = length,
                             .pitch = (i % 2 == 1 ? call.interval : 1.0f) * std::exp2(form.between(-0.09f, 0.09f) * std::min(1.0f, 8.0f * call.spread) - 0.25f * std::abs(off)),
                             .level = effort * form.between(0.75f, 1.0f),
                             .glide = call.glide * form.between(0.4f, 1.6f),
                             .arch = call.arch * form.between(0.4f, 1.6f),
                             .open = call.open * form.between(0.6f, 1.2f)});
            at += length + call.pause * pace * form.between(0.45f, 1.8f);
        }
        chaos = form.between(0.2f, 0.8f);

        left = 1.0f / (1.0f + distance / call.carry);

        // far away only the low notes arrive
        air.tune(1200.0f + 11000.0f * std::exp(-distance / 180.0f), 0.7f);
        hiss.tune(std::min(2.6f * SOUND / this->call.tract, 7000.0f), 0.7f);
    }

    float Throat::folds(const float frequency, const float effort, Noise &noise) {
        phase += frequency * period * DT;
        if (phase >= 1.0f) {
            phase -= std::floor(phase);
            odd = !odd;

            // the logistic map: order at the edges of a note, chaos where it is loud
            const float wild = call.rough * (0.35f + 0.65f * effort);
            chaos = std::clamp((3.45f + 0.54f * wild) * chaos * (1.0f - chaos), 0.01f, 0.99f);
            period = 1.0f + (0.012f + 0.05f * wild) * noise.sample() + 0.42f * wild * wild * (chaos - 0.6f);
            pulse = 1.0f - 0.5f * wild * (odd ? 1.0f : 0.0f) - 0.5f * wild * chaos + 0.08f * noise.sample();
        }
        const float tone = std::sin(TWO_PI * phase) + 0.22f * std::sin(2.0f * TWO_PI * phase) + 0.07f * std::sin(3.0f * TWO_PI * phase);

        // the folds open slowly and clap together; the harder the call, the sharper
        constexpr float WIDEST = 0.42f, SHUT = 0.62f;
        float flow = 0;
        if (phase < WIDEST) {
            flow = 0.45f * std::sin(3.14159265f * phase / WIDEST);
        } else if (phase < SHUT) {
            const float closing = (phase - WIDEST) / (SHUT - WIDEST);
            flow = -1.5f * closing * closing;
        }
        smoothed += (flow - smoothed) * std::min(1.0f, DT * TWO_PI * (700.0f + 5200.0f * effort));
        return pulse * (0.45f * (1.0f - call.edge) * tone + 1.6f * call.edge * smoothed);
    }

    void Throat::tune(const Note &note, const float within) {
        // the mouth opens quickly and closes slowly
        const float opened = note.open * std::sin(3.14159265f * std::pow(within, 0.65f));
        const float length = call.tract * (1.0f + call.stretch * std::min(1.0f, 2.2f * within));
        for (size_t i = 0; i < RESONANCES; ++i) {
            // a tube that is closed at one end; its first resonance feels the mouth most
            const float order = static_cast<float>(2 * i + 1), moves = i == 0 ? 0.85f : i == 1 ? 0.30f : 0.08f;
            const float frequency = order * SOUND / (4.0f * length) * (0.80f + moves * opened + (i == 0 ? 0.0f : 0.15f));
            const float width = 45.0f + 0.075f * frequency;
            resonances[i].tune(frequency, std::clamp(frequency / width, 1.5f, 11.0f));

            // a closed mouth keeps the high ones inside; neighbours have opposite signs
            weights[i] = (i % 2 == 0 ? 1.0f : -1.0f) * std::pow(0.56f + 0.40f * opened, static_cast<float>(i));
        }
    }

    float Throat::sample(const float age, Noise &noise) {
        while (current + 1 < notes.size() && age >= notes[current + 1].start) ++current;
        if (notes.empty()) return 0.0f;
        const Note &note = notes[current];
        const float since = age - note.start, within = std::clamp(since / note.length, 0.0f, 1.0f);
        if (--untilTuned <= 0) {
            untilTuned = TUNED;
            tune(note, within);
        }

        // new aims at uneven times
        driftPause -= DT;
        if (driftPause <= 0.0f) {
            driftPause = noise.between(0.02f, 0.12f);
            driftTarget = noise.sample();
        }
        drift.value += (driftTarget - drift.value) * DT * 28.0f;
        const float swell = std::sin(3.14159265f * within);
        float octaves = note.glide * (within - 0.5f) + note.arch * swell * swell + (0.02f + 0.10f * call.rough) * drift.value;
        if (within > 0.38f) octaves += call.breaks * std::min(1.0f, (within - 0.38f) * 25.0f);
        const float rising = 1.0f - std::exp(-since / call.attack), falling = std::clamp((1.0f - within) / 0.28f, 0.0f, 1.0f);
        const float level = within < 1.0f ? rising * falling * falling * (3.0f - 2.0f * falling) * std::exp(-call.decay * within) * note.level : 0.0f;
        const float effort = std::clamp(level * (0.55f + 0.45f * swell), 0.0f, 1.0f);

        // soft parts that flap in the stream, each time a little differently
        flap += call.flutter * (1.0f + 0.35f * drift.value) * DT;
        if (flap >= 1.0f) {
            flap -= std::floor(flap);
            flapDepth = call.depth * noise.between(0.4f, 1.0f);
        }
        const float shut = 1.0f - flapDepth * (0.5f - 0.5f * std::cos(TWO_PI * flap));
        const float voiced = folds(call.pitch * note.pitch * std::exp2(octaves), effort, noise);

        // air rushes while the folds are open
        const float gate = call.voiced > 0.0f ? 0.35f + 0.65f * std::sin(3.14159265f * phase) : 1.0f;
        const float rush = call.breath * gate * noise.sample();
        const float source = level * shut * (call.voiced * voiced + rush);
        float sum = 0;
        for (size_t i = 0; i < RESONANCES; ++i) {
            resonances[i].feed(source);
            sum += weights[i] * resonances[i].band;
        }

        // a pure tone passes nearly unchanged; some air hisses past the teeth
        hiss.feed(level * shut * rush);
        air.feed(sum * call.edge + source * (1.0f - call.edge) + 0.30f * hiss.band);
        return 0.8f * left * std::tanh(4.0f * call.loudness * air.low);
    }
} // namespace merutilm::biome::audio
