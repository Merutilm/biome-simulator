//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "MaterialSet.hpp"

#include <array>
#include <bit>
#include <fstream>
#include <stdexcept>

namespace merutilm::biome {

    namespace {
        /** First word of the file; its last byte counts the changes of the format. */
        constexpr uint32_t MAGIC = 0x314D5342;
        constexpr size_t BLOCK_BYTES = 16;
    } // namespace

    MaterialSet::MaterialSet(const uint32_t size, const uint32_t layers) :
        size(size), layers(layers), levels(static_cast<uint32_t>(std::bit_width(size))) {
        albedo.resize(offsetOf(levels, 0));
        surface.resize(albedo.size());
    }

    size_t MaterialSet::offsetOf(const uint32_t level, const uint32_t layer) const {
        const auto layerBytes = [this](const uint32_t l) {
            const size_t blocks = ((size >> l) + 3) / 4;
            return blocks * blocks * BLOCK_BYTES;
        };
        size_t offset = 0;
        for (uint32_t l = 0; l < level; ++l) offset += layerBytes(l) * layers;
        return offset + layerBytes(level) * layer;
    }

    void MaterialSet::save(const std::filesystem::path &path) const {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        const std::array<uint32_t, 3> header = {MAGIC, size, layers};
        file.write(reinterpret_cast<const char *>(header.data()), sizeof(header));
        for (const auto *blocks: {&albedo, &surface}) {
            file.write(reinterpret_cast<const char *>(blocks->data()), static_cast<std::streamsize>(blocks->size()));
        }
        file.close();
        if (!file) throw std::runtime_error("Cannot write " + path.string());
    }

    MaterialSet MaterialSet::load(const std::filesystem::path &path) {
        std::ifstream file(path, std::ios::binary);
        std::array<uint32_t, 3> header = {};
        file.read(reinterpret_cast<char *>(header.data()), sizeof(header));
        if (!file || header[0] != MAGIC) throw std::runtime_error("No material file: " + path.string());
        MaterialSet set(header[1], header[2]);
        for (auto *blocks: {&set.albedo, &set.surface}) {
            file.read(reinterpret_cast<char *>(blocks->data()), static_cast<std::streamsize>(blocks->size()));
        }
        if (!file) throw std::runtime_error("Incomplete material file: " + path.string());
        return set;
    }
} // namespace merutilm::biome
