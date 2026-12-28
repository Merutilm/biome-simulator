//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "SmokePlumes.hpp"
#include "Density.hpp"
#include <algorithm>

namespace merutilm::biome {

    namespace {
        // m, steam rises less high than the smoke: farther away it is lost in the haze
        constexpr float STEAM_DISTANCE = 20000.0f;

        /** Whether the foot of the volcano around centre stands in the sea. radius: m, of the foot */
        bool atTheCoast(const uint32_t seed, const glm::vec2 centre, const float radius) {
            constexpr int DIRECTIONS = 16;
            bool sea = false;
            for (int i = 0; i < 2 * DIRECTIONS && !sea; ++i) {
                const float angle = 6.2831853f * static_cast<float>(i) / DIRECTIONS;
                const glm::vec2 xz = centre + radius * (i < DIRECTIONS ? 1.0f : 0.6f) * glm::vec2(std::cos(angle), std::sin(angle));
                sea = calc::dry_land(xz, calc::continent(xz, seed), seed).height < 5.0f;
            }
            return sea;
        }

        /** Steam wherever the streams of the volcano around centre reach the sea. reach: m, of the foot */
        void addSteam(const uint32_t seed, const glm::vec2 centre, const float reach, std::vector<SmokePlume> &plumes) {
            constexpr float STEP = 24.0f, APART = 220.0f;

            // squares of FINE steps; only the ones at the height of the sea are looked at closely
            constexpr int FINE = 5;
            constexpr float SQUARE = FINE * STEP, STEEPEST = 1.0f;
            const size_t first = plumes.size();
            const int count = static_cast<int>(reach / SQUARE);
            std::vector<glm::vec2> shore;
            for (int k = 0; k < (2 * count + 1) * (2 * count + 1); ++k) {
                const glm::vec2 xz = centre + SQUARE * glm::vec2(k % (2 * count + 1) - count, k / (2 * count + 1) - count);
                if (std::abs(calc::dry_land(xz, calc::continent(xz, seed), seed).height) < STEEPEST * SQUARE) shore.push_back(xz);
            }
            for (size_t k = 0; k < shore.size() * FINE * FINE; ++k) {
                const int part = static_cast<int>(k % (FINE * FINE));
                const glm::vec2 xz = shore[k / (FINE * FINE)] + STEP * glm::vec2(part % FINE - FINE / 2, part / FINE - FINE / 2);
                const calc::DryLand land = calc::dry_land(xz, calc::continent(xz, seed), seed);
                const bool molten = land.lava > 0.5f && std::abs(land.height) < 14.0f;
                const bool known = !molten || std::any_of(plumes.begin() + static_cast<std::ptrdiff_t>(first), plumes.end(), [&](const SmokePlume &other) {
                    return glm::distance(glm::vec2(other.vent.x, other.vent.z), xz) < APART;
                });

                // the relief of the shore moves the line of the water
                const bool contact = !known && std::abs(calc::terrain_column(xz, seed).height) < 3.0f;
                if (!contact) continue;
                const uint32_t dice = calc::hash_lattice({static_cast<int>(xz.x), 38, static_cast<int>(xz.y)}, seed + 180u);
                const float strength = calc::dice_share(dice, 0u, 255u);
                plumes.push_back({.vent = {xz.x, 0.0f, xz.y, 20.0f + 22.0f * strength},
                                  .nature = {4.0f + 3.0f * strength, 3.0f + 2.0f * strength, 55.0f + 50.0f * strength, 0.0f},
                                  .glow = {0.0f, 1000.0f * calc::dice_share(dice, 8u, 1023u), 0.0f, 0.0f}});
            }
        }
    } // namespace

    std::vector<SmokePlume> smokePlumesNear(const uint32_t seed, const glm::vec2 centre, const float radius, const size_t limit) {
        const int rings = static_cast<int>(std::ceil(radius / calc::VOLCANO_CELL));
        const glm::ivec2 own = glm::ivec2(glm::floor(centre / calc::VOLCANO_CELL));
        std::vector<SmokePlume> plumes;
        for (int k = 0; k < (2 * rings + 1) * (2 * rings + 1); ++k) {
            const glm::ivec2 square = own + glm::ivec2(k % (2 * rings + 1) - rings, k / (2 * rings + 1) - rings);
            glm::vec2 middle;
            const float foot = calc::volcano_place(square, seed, middle);
            const float away = glm::distance(middle, centre);
            const bool volcanic = foot > 800.0f && away < radius && calc::zone_ground(middle, seed).biome == Biome::VOLCANIC;
            const calc::Crater crater = volcanic ? calc::dry_land(middle, calc::continent(middle, seed), seed).crater : calc::Crater{};
            if (!crater.lava || crater.share > 0.5f) continue;

            // some only fume, others stand under a dark column
            const uint32_t dice = calc::hash_lattice({square.x, 37, square.y}, seed + 180u);
            const float strength = calc::dice_share(dice, 0u, 255u), ash = calc::dice_share(dice, 8u, 255u);
            const float lava = calc::CRATER_POND * crater.radius;
            plumes.push_back({.vent = {middle.x, crater.level, middle.y, std::min(lava, 60.0f + 200.0f * strength) * 0.8f},
                              .nature = {5.5f + 6.0f * strength, 1.6f + 4.4f * strength, 260.0f + 380.0f * strength, 0.15f + 0.8f * ash * strength},
                              .glow = {lava, 1000.0f * calc::dice_share(dice, 16u, 1023u), 0.0f, 0.0f}});
            if (away < STEAM_DISTANCE + foot && atTheCoast(seed, middle, foot)) addSteam(seed, middle, foot, plumes);
        }
        std::ranges::sort(plumes, {}, [centre](const SmokePlume &plume) { return glm::distance(glm::vec2(plume.vent.x, plume.vent.z), centre); });
        if (plumes.size() > limit) plumes.resize(limit);
        return plumes;
    }
} // namespace merutilm::biome
