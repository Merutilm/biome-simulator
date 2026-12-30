//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "ScannedMaterial.hpp"
#include "render/MaterialLayers.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

namespace merutilm::biome {

    namespace {
        /** One picture of a scan, squeezed to size x size texels, the lowest row first: v points up as the green of the normals. */
        std::vector<uint8_t> loadPicture(const std::filesystem::path &path, const uint32_t size, const int32_t channels) {
            int32_t width = 0, height = 0, stored = 0;
            const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
                    stbi_load(path.string().c_str(), &width, &height, &stored, channels), &stbi_image_free);
            const int32_t side = static_cast<int32_t>(size);
            if (!pixels) throw std::runtime_error("Material picture not found: " + path.string());
            if (width != side || height < side || height % side != 0) {
                throw std::runtime_error("Material picture of a wrong size: " + path.string());
            }
            const size_t rows = height / side, stride = static_cast<size_t>(side) * channels;
            std::vector<uint8_t> out(stride * side);
            for (size_t y = 0; y < size; ++y) {
                const size_t from = (size - 1 - y) * rows;
                for (size_t i = 0; i < stride; ++i) {
                    uint32_t sum = 0;
                    for (size_t r = 0; r < rows; ++r) sum += pixels.get()[(from + r) * stride + i];
                    out[y * stride + i] = static_cast<uint8_t>((sum + rows / 2) / rows);
                }
            }
            return out;
        }

        /** Stretches the heights so that all but the lowest and the highest percent fill 0 .. 255. */
        void stretchHeights(std::vector<uint8_t> &heights) {
            std::array<size_t, 256> count = {};
            for (const uint8_t h: heights) ++count[h];
            const size_t rest = heights.size() / 100;
            int32_t low = 0, high = 255;
            for (size_t below = count[0]; below <= rest; below += count[++low]) {}
            for (size_t above = count[255]; above <= rest; above += count[--high]) {}
            const float scale = 255.0f / static_cast<float>(std::max(high - low, 1));
            for (uint8_t &h: heights) {
                h = static_cast<uint8_t>(std::clamp(static_cast<float>(h - low) * scale + 0.5f, 0.0f, 255.0f));
            }
        }
    } // namespace

    const char *scannedMaterialName(const uint32_t layer) {
        switch (layer) {
            case MaterialLayer::ROCK: return "rock_face_03";
            case MaterialLayer::SOIL: return "dirt_floor";
            case MaterialLayer::GRASS_GROUND: return "grass_ground";
            case MaterialLayer::SAND: return "sand_03";
            case MaterialLayer::SNOW: return "snow_02";
            case MaterialLayer::LITTER: return "forest_leaves_03";
            case MaterialLayer::LAVA_ROCK: return "dark_rock";
            case MaterialLayer::GRAVEL: return "gray_rocks";
            case MaterialLayer::CRACKED: return "mud_cracked_dry_03";
            case MaterialLayer::BEDDED_ROCK: return "cliff_side";
            case MaterialLayer::SANDSTONE: return "worn_rock_natural_01";
            case MaterialLayer::LIMESTONE: return "rock_boulder_dry";
            case MaterialLayer::MOSSY_ROCK: return "mossy_rock";
            case MaterialLayer::FOREST_FLOOR: return "forest_ground_04";
            case MaterialLayer::MUD: return "brown_mud_03";
            case MaterialLayer::LATERITE: return "red_laterite_soil_stones";
            case MaterialLayer::ASH: return "burned_ground_01";
            case MaterialLayer::RED_SAND: return "red_sand";
            case MaterialLayer::SCREE: return "rocks_ground_06";
            case MaterialLayer::PEBBLES: return "ganges_river_pebbles";
            case MaterialLayer::PINE_BARK: return "pine_bark";
            case MaterialLayer::OAK_BARK: return "jolcham_oak_bark_01";
            case MaterialLayer::PALM_BARK: return "palm_tree_bark";
            case MaterialLayer::REDWOOD_BARK: return "metasequoia_bark";
            case MaterialLayer::PLANE_BARK: return "bark_platanus";
            case MaterialLayer::CHERRY_BARK: return "sakura_bark";
            default: return nullptr;
        }
    }

    void loadScannedMaterial(const std::filesystem::path &directory, const char *name, const uint32_t size,
                             std::byte *albedo, std::byte *surface) {
        const auto picture = [&](const char *kind, const int32_t channels) {
            return loadPicture(directory / (std::string(name) + kind + ".jpg"), size, channels);
        };
        const std::vector<uint8_t> color = picture("_albedo", 3), normal = picture("_normal", 3), arm = picture("_arm", 3);
        std::vector<uint8_t> height = picture("_height", 1);
        stretchHeights(height);
        for (size_t i = 0; i < height.size(); ++i) {
            for (size_t c = 0; c < 3; ++c) albedo[i * 4 + c] = std::byte(color[i * 3 + c]);
            albedo[i * 4 + 3] = std::byte(height[i]);
            surface[i * 4 + 0] = std::byte(normal[i * 3 + 0]);
            surface[i * 4 + 1] = std::byte(normal[i * 3 + 1]);
            surface[i * 4 + 2] = std::byte(arm[i * 3 + 1]);
            surface[i * 4 + 3] = std::byte(arm[i * 3 + 0]);
        }
    }
} // namespace merutilm::biome
