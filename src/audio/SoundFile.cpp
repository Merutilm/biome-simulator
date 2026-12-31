//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "SoundFile.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <stdexcept>

// the code itself is compiled as C, see CMakeLists.txt
#define STB_VORBIS_HEADER_ONLY
#include <stb_vorbis.c>

namespace merutilm::biome::audio {

    namespace {
        using Bytes = std::span<const uint8_t>;

        /** Little endian number of up to 4 bytes. */
        uint32_t numberAt(const Bytes bytes, const size_t at, const size_t count) {
            if (at + count > bytes.size()) throw std::runtime_error("the file ends too early");
            uint32_t value = 0;
            for (size_t i = 0; i < count; ++i) value |= static_cast<uint32_t>(bytes[at + i]) << (8 * i);
            return value;
        }

        bool isTag(const Bytes bytes, const size_t at, const char *tag) { return at + 4 <= bytes.size() && std::memcmp(bytes.data() + at, tag, 4) == 0; }

        /** One sample, -1 .. 1. */
        float sampleAt(const Bytes bytes, const size_t at, const size_t width, const bool isFloat) {
            const uint32_t raw = numberAt(bytes, at, width);
            float value;
            if (isFloat) {
                std::memcpy(&value, &raw, sizeof(value));
                if (!std::isfinite(value)) value = 0;
            } else if (width == 1) {
                // the only one without a sign
                value = (static_cast<float>(raw) - 128.0f) / 128.0f;
            } else {
                value = static_cast<float>(static_cast<int32_t>(raw << (32 - 8 * width))) / 2147483648.0f;
            }
            return value;
        }

        Recording readWav(const Bytes bytes) {
            constexpr uint32_t PCM = 1, FLOAT = 3, EXTENSIBLE = 0xFFFE;
            if (!isTag(bytes, 0, "RIFF") || !isTag(bytes, 8, "WAVE")) throw std::runtime_error("not a WAV file");
            uint32_t format = 0, channels = 0, rate = 0, bits = 0;
            Bytes data;
            for (size_t at = 12; at + 8 <= bytes.size() && data.empty();) {
                const size_t size = numberAt(bytes, at + 4, 4), start = at + 8;
                if (isTag(bytes, at, "fmt ")) {
                    format = numberAt(bytes, start, 2);
                    channels = numberAt(bytes, start + 2, 2);
                    rate = numberAt(bytes, start + 4, 4);
                    bits = numberAt(bytes, start + 14, 2);
                    if (format == EXTENSIBLE) format = numberAt(bytes, start + 24, 2);
                } else if (isTag(bytes, at, "data")) {
                    // recorders that were cut off leave a size that is too large
                    data = bytes.subspan(start, std::min(size, bytes.size() - start));
                }

                // chunks begin at even places
                at = start + size + size % 2;
            }
            const bool isFloat = format == FLOAT && bits == 32;
            const bool isPcm = format == PCM && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
            if (channels == 0 || rate == 0 || (!isFloat && !isPcm)) throw std::runtime_error("unknown kind of WAV file");
            const size_t width = bits / 8, frame = width * channels;
            Recording result = {.samples = std::vector<float>(data.size() / frame), .rate = static_cast<float>(rate)};
            for (size_t i = 0; i < result.samples.size(); ++i) {
                float sum = 0;
                for (size_t c = 0; c < channels; ++c) sum += sampleAt(data, i * frame + c * width, width, isFloat);
                result.samples[i] = sum / static_cast<float>(channels);
            }
            return result;
        }

        Recording readOgg(const Bytes bytes) {
            int32_t channels = 0, rate = 0;
            int16_t *decoded = nullptr;
            const int32_t frames = stb_vorbis_decode_memory(bytes.data(), static_cast<int32_t>(bytes.size()), &channels, &rate, &decoded);
            const std::unique_ptr<int16_t, decltype(&std::free)> owner(decoded, &std::free);
            if (frames <= 0 || channels <= 0 || rate <= 0) throw std::runtime_error("not an Ogg Vorbis file");
            Recording result = {.samples = std::vector<float>(static_cast<size_t>(frames)), .rate = static_cast<float>(rate)};
            const auto width = static_cast<size_t>(channels);
            for (size_t i = 0; i < result.samples.size(); ++i) {
                float sum = 0;
                for (size_t c = 0; c < width; ++c) sum += static_cast<float>(decoded[i * width + c]) / 32768.0f;
                result.samples[i] = sum / static_cast<float>(channels);
            }
            return result;
        }

        /** The loudest 50 ms of every recording get the same strength; a short click is not raised beyond the range. */
        void level(Recording &recording) {
            constexpr float LOUDNESS = 0.16f, HIGHEST = 0.8f;
            const size_t window = std::clamp<size_t>(static_cast<size_t>(0.05f * recording.rate), 1, recording.samples.size());
            double sum = 0, loudest = 0;
            float peak = 0;
            for (size_t i = 0; i < recording.samples.size(); ++i) {
                const float x = recording.samples[i];
                sum += static_cast<double>(x) * x;
                if (i >= window) sum -= static_cast<double>(recording.samples[i - window]) * recording.samples[i - window];
                loudest = std::max(loudest, sum);
                peak = std::max(peak, std::abs(x));
            }
            if (peak < 1e-4f) throw std::runtime_error("nothing but silence");
            const float strength = static_cast<float>(std::sqrt(loudest / static_cast<double>(window)));
            const float gain = std::min(LOUDNESS / strength, HIGHEST / peak);
            for (float &x: recording.samples) x *= gain;
        }
    } // namespace

    Recording readSoundFile(const std::filesystem::path &file) {
        std::ifstream input(file, std::ios::binary);
        if (!input) throw std::runtime_error("cannot be opened");
        const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
        Recording result = isTag(bytes, 0, "OggS") ? readOgg(bytes) : readWav(bytes);
        if (result.samples.empty()) throw std::runtime_error("no samples");
        level(result);
        return result;
    }
} // namespace merutilm::biome::audio
