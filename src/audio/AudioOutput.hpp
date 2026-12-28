//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <functional>
#include <span>
#include <thread>

namespace merutilm::biome::audio {

    /**
     * Plays what a function computes, on a thread of its own. Uses ALSA (PipeWire and PulseAudio offer it, too); built without
     * it or without a sound card there is no sound, the rest goes on.
     */
    class AudioOutput {
    public:
        /** Fills left and right samples in turn, 48000 per s. */
        using Fill = std::function<void(std::span<float>)>;

    private:
        std::jthread thread = {};

    public:
        /** fill must stay valid as long as this object. */
        explicit AudioOutput(Fill fill);

        /** Waits for the thread. */
        ~AudioOutput() = default;

        AudioOutput(const AudioOutput &) = delete;
        AudioOutput &operator=(const AudioOutput &) = delete;
        AudioOutput(AudioOutput &&) = delete;
        AudioOutput &operator=(AudioOutput &&) = delete;

    private:
        static void run(const std::stop_token &stop, const Fill &fill);
    };
} // namespace merutilm::biome::audio
