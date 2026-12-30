//
// Created by Claude Opus 5.6 on 2026-12-27.
// Modified by Claude Opus 5.6 on 2026-12-30.
//
// The biomes of the caves: the rock (depth, geology), the climate above and noises of about 1 km decide.
// CPU mirror of shaders/include/cave_biome.glsl (keep in sync). They do not change the shape of the caves.

#pragma once
#include <array>
#include <cstdint>
#include "../localization/TextKey.hpp"
#include "Climate.hpp"

namespace merutilm::biome {

    enum class CaveBiome : uint8_t { DRIPSTONE, GRANITE, CRYSTAL, BASALT, LAVA, HALL, MUSHROOM, ICE, MINE, COUNT };

    inline constexpr std::array<const char *, static_cast<size_t>(CaveBiome::COUNT)> CAVE_BIOME_NAMES = {
            "cave-dripstone", "cave-granite", "cave-crystal", "cave-basalt", "cave-lava", "cave-hall", "cave-mushroom", "cave-ice", "cave-mine"};

    /** What the player reads: Localization::get. */
    inline constexpr std::array<TextKey, static_cast<size_t>(CaveBiome::COUNT)> CAVE_BIOME_TEXTS = [] {
        using enum TextKey;
        return std::array<TextKey, static_cast<size_t>(CaveBiome::COUNT)>{
            CAVE_DRIPSTONE, CAVE_GRANITE, CAVE_CRYSTAL, CAVE_BASALT, CAVE_LAVA, CAVE_HALL, CAVE_MUSHROOM, CAVE_ICE, CAVE_MINE};
    }();

    inline constexpr std::array<glm::vec3, static_cast<size_t>(CaveBiome::COUNT)> CAVE_BIOME_COLORS = {{
            {0.72f, 0.64f, 0.50f}, {0.70f, 0.56f, 0.52f}, {0.52f, 0.66f, 1.00f}, {0.36f, 0.37f, 0.42f},
            {1.00f, 0.42f, 0.14f}, {0.62f, 0.62f, 0.58f}, {0.36f, 0.86f, 0.72f}, {0.72f, 0.90f, 1.00f},
            {0.78f, 0.56f, 0.30f},
    }};

    /** Shares of the cave biomes at one point, 1 in all. */
    struct CaveShares {
        std::array<float, static_cast<size_t>(CaveBiome::COUNT)> shares = {};

        [[nodiscard]] float operator[](const CaveBiome biome) const { return shares[static_cast<size_t>(biome)]; }

        /** Lays a biome with a weight (0 .. 1) over the ones that are there. */
        void cover(const CaveBiome biome, const float weight) {
            for (float &share: shares) share *= 1.0f - weight;
            shares[static_cast<size_t>(biome)] += weight;
        }
    };

    /** What the ground above decides about a cave; hardly changes within 100 m. */
    struct CaveSurroundings {
        // deg C, of the ground above
        float temperature;
        float humidity;

        // shares of the volcanic zones and of the young ground (0 .. 1)
        float volcanic;
        float young;
    };

    namespace climate {
        /** height: of the ground above the cave (m). */
        inline CaveSurroundings cave_surroundings(const ClimateColumn &column, const float height) {
            const Zone &zone = column.zone;
            const auto share = [&zone](const auto &has) { return (has(zone.first) ? 1.0f - zone.blend : 0.0f) + (has(zone.second) ? zone.blend : 0.0f); };
            return {.temperature = column.temperatureSea - 0.0065f * std::max(height, 0.0f),
                    .humidity = column.humidity,
                    .volcanic = share([](const ZoneBiome &z) { return z.biome == Biome::VOLCANIC; }),
                    .young = share([](const ZoneBiome &z) { return z.young; })};
        }

        /** depth: of p below the ground (m). */
        inline CaveShares cave_shares(const glm::vec3 p, const float depth, const CaveSurroundings &above, const uint32_t seed) {
            using calc::gradient_noise;
            using glm::smoothstep;

            // the rock: limestone over granite over basalt, with massifs of granite and old lava flows in between
            const float below = -p.y + 300.0f * gradient_noise(p / 900.0f, 51u);
            const float intrusion = gradient_noise(p / 3000.0f, seed + 170u);
            const float basalt = std::max({above.young, smoothstep(5600.0f, 6400.0f, below), 1.0f - smoothstep(-0.28f, -0.20f, intrusion)});
            const float granite = (1.0f - basalt) * std::max(smoothstep(1200.0f, 1800.0f, below), smoothstep(0.08f, 0.18f, intrusion));
            CaveShares s;
            s.shares[static_cast<size_t>(CaveBiome::BASALT)] = basalt;
            s.shares[static_cast<size_t>(CaveBiome::GRANITE)] = granite;
            s.shares[static_cast<size_t>(CaveBiome::DRIPSTONE)] = 1.0f - basalt - granite;

            // the zones of the vast halls: calc::cave_shape
            s.cover(CaveBiome::HALL, smoothstep(0.10f, 0.25f, gradient_noise(p * (1.0f / 600.0f), seed + 129u)) * smoothstep(50.0f, 90.0f, depth));

            // warm and damp, not far below the forests
            s.cover(CaveBiome::MUSHROOM, smoothstep(0.02f, 0.14f, gradient_noise(p / 1400.0f, seed + 171u)) * smoothstep(3.0f, 9.0f, above.temperature) *
                                         smoothstep(0.40f, 0.60f, above.humidity) * smoothstep(20.0f, 45.0f, depth) *
                                         (1.0f - smoothstep(600.0f, 900.0f, depth)) * (1.0f - above.young));
            s.cover(CaveBiome::CRYSTAL, smoothstep(0.16f, 0.28f, gradient_noise(p / 1100.0f, seed + 172u)) * smoothstep(40.0f, 90.0f, depth) *
                                        (1.0f - smoothstep(7000.0f, 8000.0f, below)));
            s.cover(CaveBiome::ICE, (1.0f - smoothstep(-5.0f, -1.0f, above.temperature)) * (1.0f - smoothstep(350.0f, 500.0f, depth)));

            // the old mines, and what they broke into
            s.cover(CaveBiome::MINE, calc::mine_at({p.x, p.z}, seed).share * (1.0f - smoothstep(calc::MINE_DEPTH - 30.0f, calc::MINE_DEPTH + 10.0f, depth)));

            // below the volcanoes, and more and more toward the mantle
            const float fire = gradient_noise(p / 900.0f, seed + 173u);
            const float limit = glm::mix(0.45f, -1.1f, smoothstep(4000.0f, 10600.0f, below));
            const float volcano = above.volcanic * smoothstep(50.0f, 90.0f, depth) * smoothstep(-0.10f, 0.05f, fire);
            const float cold = std::max(s[CaveBiome::MUSHROOM], s[CaveBiome::ICE]);
            s.cover(CaveBiome::LAVA, std::max(volcano, smoothstep(limit, limit + 0.12f, fire) * (1.0f - cold)));
            return s;
        }
    } // namespace climate
} // namespace merutilm::biome
