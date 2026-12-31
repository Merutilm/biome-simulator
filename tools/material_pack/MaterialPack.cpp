//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "MaterialPack.hpp"
#include "BlockCompression.hpp"
#include "MaterialBake.hpp"
#include "ScannedMaterial.hpp"
#include "render/MaterialLayers.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <exception>
#include <mutex>
#include <thread>

namespace merutilm::biome {

    namespace {
        constexpr uint32_t LINEAR_STEPS = 4096;

        /** sRGB byte -> 0 .. LINEAR_STEPS - 1 of light, and back. */
        struct SrgbTables {
            std::array<uint16_t, 256> toLinear = {};
            std::array<uint8_t, LINEAR_STEPS> toSrgb = {};

            SrgbTables() {
                for (uint32_t i = 0; i < 256; ++i) {
                    const float s = static_cast<float>(i) / 255.0f;
                    const float l = s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f);
                    toLinear[i] = static_cast<uint16_t>(l * (LINEAR_STEPS - 1) + 0.5f);
                }
                for (uint32_t i = 0; i < LINEAR_STEPS; ++i) {
                    const float l = static_cast<float>(i) / (LINEAR_STEPS - 1);
                    const float s = l <= 0.0031308f ? l * 12.92f : 1.055f * std::pow(l, 1.0f / 2.4f) - 0.055f;
                    toSrgb[i] = static_cast<uint8_t>(s * 255.0f + 0.5f);
                }
            }
        };

        /** Next mip level: mean of 2 x 2 texels, of the light where the picture is sRGB (alpha never is). */
        std::vector<std::byte> halved(const std::vector<std::byte> &texels, const uint32_t size, const bool srgb) {
            static const SrgbTables TABLES;
            const uint32_t half = size / 2;
            std::vector<std::byte> out(static_cast<size_t>(half) * half * 4);
            for (size_t y = 0; y < half; ++y) {
                for (size_t x = 0; x < half; ++x) {
                    for (size_t c = 0; c < 4; ++c) {
                        const size_t at = ((y * size + x) * 2) * 4 + c;
                        const std::array<uint8_t, 4> four = {
                                std::to_integer<uint8_t>(texels[at]), std::to_integer<uint8_t>(texels[at + 4]),
                                std::to_integer<uint8_t>(texels[at + size * 4]), std::to_integer<uint8_t>(texels[at + size * 4 + 4])};
                        uint32_t sum = 2;
                        for (const uint8_t t: four) sum += srgb && c < 3 ? TABLES.toLinear[t] : t;
                        out[(y * half + x) * 4 + c] = std::byte(srgb && c < 3 ? TABLES.toSrgb[sum / 4] : static_cast<uint8_t>(sum / 4));
                    }
                }
            }
            return out;
        }

        /** Compresses all levels of a layer into its places of the array. */
        void compressLevels(std::vector<std::byte> texels, const MaterialSet &set, const uint32_t layer, const bool srgb,
                            std::vector<std::byte> &array) {
            for (uint32_t level = 0; level < set.levels; ++level) {
                const uint32_t size = set.size >> level;

                // height or coverage has little to do with the colour, neither the two slopes of the normal with each other
                compressBc7(texels.data(), size, size, srgb ? LoneChannel::ALPHA : LoneChannel::RED,
                            array.data() + set.offsetOf(level, layer));
                if (size > 1) texels = halved(texels, size, srgb);
            }
        }
    } // namespace

    MaterialSet buildMaterials(const std::filesystem::path &directory, const uint32_t size) {
        MaterialSet set(size, MaterialLayer::COUNT);
        const auto build = [&](const uint32_t layer) {
            std::vector<std::byte> albedo(static_cast<size_t>(size) * size * 4), surface(albedo.size());
            if (const char *name = scannedMaterialName(layer); name != nullptr) {
                loadScannedMaterial(directory, name, size, albedo.data(), surface.data());
                if (layer == MaterialLayer::SAND) rippleSand(size, albedo.data(), surface.data());
            } else if (layer == MaterialLayer::CINDERS) {
                std::vector<std::byte> gravel(albedo.size()), gravelSurface(albedo.size());
                loadScannedMaterial(directory, scannedMaterialName(MaterialLayer::LAVA_ROCK), size, albedo.data(), surface.data());
                loadScannedMaterial(directory, scannedMaterialName(MaterialLayer::GRAVEL), size, gravel.data(), gravelSurface.data());
                mixCinders(size, albedo.data(), surface.data(), gravel.data(), gravelSurface.data());
            } else {
                bakeMaterial(layer, size, albedo.data(), surface.data());
            }
            compressLevels(std::move(albedo), set, layer, true, set.albedo);
            compressLevels(std::move(surface), set, layer, false, set.surface);
        };

        std::atomic<uint32_t> nextLayer = 0;
        std::exception_ptr failure;
        std::mutex failureMutex;
        const auto work = [&] {
            try {
                for (uint32_t l = nextLayer++; l < set.layers; l = nextLayer++) build(l);
            } catch (...) {
                const std::scoped_lock lock(failureMutex);
                failure = std::current_exception();
            }
        };
        {
            std::vector<std::jthread> pool;
            for (uint32_t t = 0; t < std::max(std::thread::hardware_concurrency(), 1u); ++t) pool.emplace_back(work);
        }
        if (failure) std::rethrow_exception(failure);
        return set;
    }
} // namespace merutilm::biome
