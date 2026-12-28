//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "AudioOutput.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#ifdef BIOME_SIM_ALSA
#include <alsa/asoundlib.h>
#endif

namespace merutilm::biome::audio {

    AudioOutput::AudioOutput(Fill fill) {
        // capture hook: BIOME_SIM_MUTE: no sound during tests
        if (std::getenv("BIOME_SIM_MUTE") == nullptr) {
            thread = std::jthread([fill = std::move(fill)](const std::stop_token &stop) { run(stop, fill); });
        }
    }

#ifdef BIOME_SIM_ALSA
    namespace {
        void ignoreError(const char *, int, const char *, int, const char *, ...) {}
    } // namespace

    void AudioOutput::run(const std::stop_token &stop, const Fill &fill) {
        // us; a third of it is computed at a time
        constexpr unsigned int LATENCY = 70000;
        constexpr unsigned int RATE = 48000;

        // it would write to the terminal by itself
        snd_lib_error_set_handler(&ignoreError);
        snd_pcm_t *device = nullptr;
        if (const int error = snd_pcm_open(&device, "default", SND_PCM_STREAM_PLAYBACK, 0); error < 0) {
            std::printf("[audio] no sound: %s\n", snd_strerror(error));
            return;
        }
        int error = snd_pcm_set_params(device, SND_PCM_FORMAT_FLOAT, SND_PCM_ACCESS_RW_INTERLEAVED, 2, RATE, 1, LATENCY);
        std::array<float, 2 * 1024> samples = {};
        while (error >= 0 && !stop.stop_requested()) {
            fill(samples);
            const snd_pcm_sframes_t written = snd_pcm_writei(device, samples.data(), samples.size() / 2);

            // after a pause of the computer the device has to start again
            if (written < 0) error = snd_pcm_recover(device, static_cast<int>(written), 1);
        }
        if (error < 0) std::printf("[audio] the sound stopped: %s\n", snd_strerror(error));
        snd_pcm_drop(device);
        snd_pcm_close(device);
    }
#else
    void AudioOutput::run(const std::stop_token &, const Fill &) { std::printf("[audio] built without ALSA: no sound\n"); }
#endif
} // namespace merutilm::biome::audio
