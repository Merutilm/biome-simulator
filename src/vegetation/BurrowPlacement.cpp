//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "BurrowPlacement.hpp"
#include "GroundPlacement.hpp"
#include "TraceMeshes.hpp"
#include "TreeGenerator.hpp"
#include "terrain/Climate.hpp"
#include "terrain/Puddles.hpp"
#include "terrain/Trails.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>

namespace merutilm::biome {

    namespace {
        // rise per m of the ground at a mouth, and m by which it may differ from a plane there
        constexpr float MAX_SLOPE = 0.14f;
        constexpr float MAX_ROUGHNESS = 0.10f;

        // m above rivers and lakes
        constexpr float ABOVE_WATER = 1.5f;

        /** Size of the mounds in a biome, 0: nothing digs there. */
        float burrowSize(const Biome biome) {
            switch (biome) {
                case Biome::GRASSLAND:
                case Biome::FLOWER_MEADOW:
                case Biome::HEATH:
                case Biome::TERRACE_STEPPE:
                case Biome::LAVENDER:
                case Biome::MEDITERRANEAN: return 1.0f;
                case Biome::SAVANNA: return 1.25f;

                // marmots
                case Biome::ALPINE:
                case Biome::TUNDRA: return 1.4f;
                default: return 0.0f;
            }
        }

        /** The place in the world that trail_plane turns into q: the plane is bent so little that a few steps suffice. */
        glm::vec2 worldOf(const glm::vec2 q, const uint32_t seed) {
            const auto turnedBack = [](const glm::vec2 v) { return glm::vec2(0.891007f * v.x + 0.453990f * v.y, -0.453990f * v.x + 0.891007f * v.y); };
            glm::vec2 xz = turnedBack(q);
            for (uint32_t i = 0; i < 24; ++i) xz += turnedBack(q - calc::trail_plane(xz, seed));
            return xz;
        }

        /** The nearest place around xz where the rain leaves no puddle under a mound; nothing if none is near enough. */
        std::optional<glm::vec2> dryBeside(const glm::vec2 xz) {
            // m: the bare ground of the warren reaches a little farther (trails.glsl)
            constexpr std::array REACHES = {0.0f, 0.5f, 1.0f, 1.5f};
            const auto dry = [](const glm::vec2 at) {
                // m, steps closer than the narrowest arm of a puddle
                constexpr float RADIUS = 0.95f, STEP = 0.19f;
                bool all = true;
                for (int32_t i = 0; i < 121 && all; ++i) {
                    const glm::vec2 way = STEP * glm::vec2(i % 11 - 5, i / 11 - 5);
                    all = glm::length(way) > RADIUS || calc::rain_puddle({at.x + way.x, 0.0f, at.y + way.y}, 1.0f, 1.0f) < 0.1f;
                }
                return all;
            };
            for (const float reach: REACHES) {
                for (uint32_t k = 0; k < 8; ++k) {
                    const float angle = 0.25f * std::numbers::pi_v<float> * static_cast<float>(k);
                    const glm::vec2 at = xz + reach * glm::vec2(std::cos(angle), std::sin(angle));
                    if (dry(at)) return at;
                }
            }
            return std::nullopt;
        }
    } // namespace

    std::vector<Plant> placeBurrows(const uint32_t seed, const glm::ivec2 cell) {
        static const auto SPECIES = static_cast<uint16_t>(
                std::ranges::find(defaultSpecies(), TreeArchetype::BURROW, &TreeSpecies::archetype) - defaultSpecies().begin());
        std::vector<Plant> out;
        constexpr auto SIZE = static_cast<float>(PLANT_CELL);
        const glm::vec2 corner = glm::vec2(cell) * SIZE;

        // the cells of the paths under this one
        std::vector<glm::ivec2> candidates;
        constexpr int32_t SAMPLES = 5;
        for (int32_t i = 0; i < SAMPLES * SAMPLES; ++i) {
            const glm::vec2 at = corner + SIZE * (glm::vec2(i % SAMPLES, i / SAMPLES) * 0.3f - 0.1f);
            const glm::ivec2 there = glm::ivec2(glm::floor(calc::trail_plane(at, seed) / calc::TRAIL_CELL));
            if (std::ranges::find(candidates, there) == candidates.end()) candidates.push_back(there);
        }
        for (const glm::ivec2 candidate: candidates) {
            const calc::Warren warren = calc::warren_of(candidate, seed);
            for (uint32_t i = 0; i < warren.holes; ++i) {
                const std::optional<Plant> burrow = [&]() -> std::optional<Plant> {
                    const std::optional<glm::vec2> place = dryBeside(worldOf(warren.at[i], seed));
                    if (!place) return std::nullopt;
                    const glm::vec2 xz = *place;
                    if (glm::ivec2(glm::floor(xz / SIZE)) != cell || calc::warren_at(xz, seed) <= 0.0f) return std::nullopt;
                    const calc::TerrainColumn column = calc::terrain_column(xz, seed);
                    const float height = calc::surface_height(column, seed);
                    if (height < 2.0f || column.water.kind == calc::InlandWater::LAVA) return std::nullopt;
                    if (column.water.kind != calc::InlandWater::NONE && height < column.water.level + ABOVE_WATER) return std::nullopt;
                    const auto heightAt = [&](const float x, const float z) { return calc::surface_height(xz.x + x, xz.y + z, seed); };
                    const glm::vec2 low = {heightAt(-1.0f, 0.0f), heightAt(0.0f, -1.0f)}, high = {heightAt(1.0f, 0.0f), heightAt(0.0f, 1.0f)};
                    const glm::vec2 rise = 0.5f * (high - low);
                    const glm::vec2 bump = 0.5f * (high + low) - height;
                    if (glm::length(rise) > MAX_SLOPE || std::max(std::abs(bump.x), std::abs(bump.y)) > MAX_ROUGHNESS) return std::nullopt;
                    const BiomeSample there = climate::sample(climate::climate_column(xz, seed), height, 1.0f, column.water);
                    const uint32_t dice = calc::finish_hash(warren.dice + i * 0x9E3779B9u + 7u);
                    const float size = burrowSize(there.blend < 0.5f ? there.primary : there.secondary);
                    if (size <= 0.0f || there.temperature < -4.0f || column.swamp > 0.3f) return std::nullopt;

                    // on the mesh, which cuts the crests off
                    const float drawn = DrawnGround(seed).height(xz);
                    if (!std::isfinite(drawn)) return std::nullopt;

                    // down the hill, on level ground anywhere
                    const float any = 2.0f * std::numbers::pi_v<float> * static_cast<float>(dice & 1023u) / 1024.0f;
                    const glm::vec2 mouth = -rise + 0.02f * glm::vec2(std::sin(any), std::cos(any));
                    const float luck = static_cast<float>((dice >> 10) & 1023u) / 1023.0f;
                    return Plant{.position = {xz.x, drawn - 0.02f, xz.y},
                                 .yaw = std::atan2(mouth.x, mouth.y),
                                 .scale = size * (0.85f + 0.35f * luck),
                                 .tint = 0.88f + 0.24f * static_cast<float>((dice >> 20) & 1023u) / 1023.0f,
                                 .species = SPECIES,
                                 .variant = static_cast<uint8_t>((calc::warren_forsaken(warren, i) ? mesh::OLD_BURROW : 0u) + (glm::length(rise) > mesh::BURROW_STEEP ? 1u : 0u))};
                }();
                if (burrow) out.push_back(*burrow);
            }
        }
        return out;
    }
} // namespace merutilm::biome
