//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <array>
#include <filesystem>
#include <span>
#include <string>
#include <vector>
#include "SoundFile.hpp"
#include "SoundKey.hpp"

namespace merutilm::biome::audio {

    /** The recorded sounds, several takes of each. What has none is computed (SoundScape). */
    class Recordings {
        std::array<std::vector<Recording>, SOUND_TYPES> takes = {};

    public:
        /**
         * Reads all files below a folder. Those that cannot be read or belong to no sound are named on stderr and left out. A
         * folder that does not exist holds none.
         */
        [[nodiscard]] static Recordings load(const std::filesystem::path &folder);

        /** The takes of a sound; for feet those on this ground, or else those for every ground. */
        [[nodiscard]] std::span<const Recording> find(SoundKey key, Ground ground) const;

        /** Where the files of a type lie, without number and extension: step/boot/grass, animal/wolf_howl. */
        [[nodiscard]] static std::string pathOf(uint32_t type);
    };
} // namespace merutilm::biome::audio
