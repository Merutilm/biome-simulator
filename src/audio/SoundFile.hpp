//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <filesystem>
#include <vector>

namespace merutilm::biome::audio {

    /** A recorded sound with one channel: its direction comes from its place in the world. */
    struct Recording {
        std::vector<float> samples = {};

        // samples per s
        float rate = 48000;
    };

    /**
     * Reads .ogg (Vorbis) or .wav (PCM of 8 to 32 bits, float) and mixes the channels into one, as loud as all others: files from
     * different places are. Throws when it cannot be read.
     */
    [[nodiscard]] Recording readSoundFile(const std::filesystem::path &file);
} // namespace merutilm::biome::audio
