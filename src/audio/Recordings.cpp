//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "Recordings.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <map>
#include <stdexcept>
#include <string_view>

namespace merutilm::biome::audio {

    namespace {
#define BIOME_SIM_SOUND_KEY(name, path) path,
        constexpr std::array<std::string_view, static_cast<size_t>(SoundKey::COUNT)> PATHS = {BIOME_SIM_SOUND_KEYS(BIOME_SIM_SOUND_KEY)};
#undef BIOME_SIM_SOUND_KEY
        constexpr std::array<std::string_view, GROUNDS> GROUND_NAMES = {"snow", "sand", "grass", "leaves", "rock", "water"};

        /** animal/crow_2 is a take of animal/crow. */
        std::string withoutNumber(const std::string &path) {
            const size_t last = path.find_last_not_of("0123456789");
            const bool numbered = last != std::string::npos && last + 1 < path.size() && path[last] == '_';
            return numbered ? path.substr(0, last) : path;
        }

        std::string extensionOf(const std::filesystem::path &file) {
            std::string extension = file.extension().string();
            std::ranges::transform(extension, extension.begin(), [](const char c) { return static_cast<char>(std::tolower(static_cast<uint8_t>(c))); });
            return extension;
        }
    } // namespace

    std::string Recordings::pathOf(const uint32_t type) {
        constexpr auto COUNT = static_cast<uint32_t>(SoundKey::COUNT);
        if (type < COUNT) return std::string(PATHS[type]);
        constexpr std::array<SoundKey, 3> FEET = {SoundKey::STEP, SoundKey::HOOF, SoundKey::PAD};
        const uint32_t foot = (type - COUNT) / static_cast<uint32_t>(GROUNDS), ground = (type - COUNT) % static_cast<uint32_t>(GROUNDS);
        return std::string(PATHS[static_cast<size_t>(FEET[foot])]) + "/" + std::string(GROUND_NAMES[ground]);
    }

    Recordings Recordings::load(const std::filesystem::path &folder) {
        Recordings result;
        if (!std::filesystem::is_directory(folder)) return result;
        std::map<std::string, uint32_t> types;
        for (uint32_t type = 0; type < SOUND_TYPES; ++type) types.emplace(pathOf(type), type);

        // notes on where the files come from may lie beside them
        std::vector<std::filesystem::path> files;
        for (const auto &entry: std::filesystem::recursive_directory_iterator(folder)) {
            const std::string extension = extensionOf(entry.path());
            if (entry.is_regular_file() && extension != ".md" && extension != ".txt") files.push_back(entry.path());
        }
        std::ranges::sort(files);
        for (const std::filesystem::path &file: files) {
            try {
                const std::string extension = extensionOf(file);
                if (extension != ".ogg" && extension != ".wav") throw std::runtime_error("only .ogg and .wav can be read");
                const auto type = types.find(withoutNumber(file.lexically_relative(folder).replace_extension().generic_string()));
                if (type == types.end()) throw std::runtime_error("no sound has this name, see SoundKey.hpp");
                result.takes[type->second].push_back(readSoundFile(file));
            } catch (const std::exception &e) {
                std::fprintf(stderr, "[sound] %s left out: %s\n", file.string().c_str(), e.what());
            }
        }
        return result;
    }

    std::span<const Recording> Recordings::find(const SoundKey key, const Ground ground) const {
        const std::vector<Recording> &own = takes[soundTypeOf(key, ground)];
        return own.empty() ? takes[static_cast<size_t>(key)] : own;
    }
} // namespace merutilm::biome::audio
