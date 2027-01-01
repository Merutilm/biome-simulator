//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "NestPlacement.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include "terrain/Density.hpp"

namespace merutilm::biome {

    namespace {
        /** Whether a species gets the large nests of crows and birds of prey, which build in conifers and dead trees. */
        bool largeNests(const TreeSpecies &species) { return species.needleLeaves || species.leafless; }

        bool carriesNests(const TreeSpecies &species) { return species.archetype == TreeArchetype::SPACE_COLONIZATION && !species.understory; }

        /** A piece of a branch near a fork. */
        struct Wood {
            glm::vec3 from, to;
            float radius;
        };

        /** Distance of a branch from the middle of an ellipsoid, 1 on its surface, and where it comes nearest. */
        struct Gap {
            float distance;
            glm::vec3 towards;
        };

        Gap gapTo(const Wood &wood, const glm::vec3 centre, const glm::vec3 extent) {
            const glm::vec3 a = (wood.from - centre) / extent, way = (wood.to - wood.from) / extent;
            const glm::vec3 nearest = a + way * std::clamp(-glm::dot(a, way) / std::max(glm::dot(way, way), 1e-8f), 0.0f, 1.0f);
            const float away = glm::length(nearest);
            return {away - 2.0f * wood.radius / (extent.x + extent.y), nearest / std::max(away, 1e-4f)};
        }

        /** How well a nest of this size is held there; 0: it would fall or a branch runs through it. */
        float hold(const std::vector<Wood> &branches, const glm::vec3 at, const float size) {
            // the cup of buildNest, and the room above it
            const glm::vec3 cup = at + glm::vec3(0, 0.072f * size, 0), cupExtent = size * glm::vec3(0.160f, 0.076f, 0.160f);
            const glm::vec3 room = at + glm::vec3(0, 0.190f * size, 0), roomExtent = size * glm::vec3(0.115f, 0.100f, 0.115f);
            constexpr float TOUCHING = 1.14f, INSIDE = 0.95f;
            constexpr uint32_t SIDES = 6;
            std::array<float, SIDES + 1> held = {};
            for (const Wood &wood: branches) {
                const Gap gap = gapTo(wood, cup, cupExtent);
                if (gap.distance < INSIDE || gapTo(wood, room, roomExtent).distance < 1.0f) return 0.0f;
                if (gap.distance < TOUCHING) {
                    const bool below = gap.towards.y < -0.45f;
                    const float turn = std::atan2(gap.towards.z, gap.towards.x) * 0.15915494f + 0.5f;
                    const uint32_t side = below ? SIDES : std::min(static_cast<uint32_t>(turn * SIDES), SIDES - 1);

                    // what ends above it holds nothing
                    if (gap.towards.y < 0.5f) held[side] = below ? 1.0f : 0.6f;
                }
            }
            float sum = 0;
            for (const float h: held) sum += h;
            return sum >= 1.2f ? sum : 0.0f;
        }
    } // namespace

    std::vector<TrunkForm::Seat> nestSeats(const TreeSpecies &species, const mesh::Skeleton &sk) {
        constexpr size_t TRIED = 30, MOST = 12;
        constexpr uint32_t TURNS = 12, HEIGHTS = 7;
        static constexpr std::array<float, 3> SMALL = {1.05f, 0.88f, 0.72f}, LARGE = {2.05f, 1.80f, 1.60f};
        std::vector<TrunkForm::Seat> seats;
        if (!carriesNests(species)) return seats;
        const std::array<float, 3> &sizes = largeNests(species) ? LARGE : SMALL;
        std::vector<size_t> forks;
        for (size_t i = 0; i < sk.nodes.size(); ++i) {
            const mesh::Node &node = sk.nodes[i];
            if (node.radius > 0.015f && node.radius < 0.08f && node.children.size() > 1) forks.push_back(i);
        }
        const size_t count = std::min(forks.size(), TRIED);
        for (size_t k = 0; k < count && seats.size() < MOST; ++k) {
            const glm::vec3 fork = sk.nodes[forks[k * forks.size() / count]].position;
            std::vector<Wood> around;
            for (const mesh::Node &node: sk.nodes) {
                if (node.parent < 0) continue;
                const glm::vec3 from = sk.nodes[node.parent].position, middle = 0.5f * (from + node.position);
                if (glm::distance(middle, fork) < 1.1f * sizes[0] + 0.5f * glm::distance(from, node.position)) around.push_back({from, node.position, node.radius});
            }
            TrunkForm::Seat best = {fork, 0.0f};
            float most = 0;
            for (const float size: sizes) {
                for (uint32_t t = 0; t < TURNS * 3 * HEIGHTS; ++t) {
                    const float turn = 6.2831853f * static_cast<float>(t % TURNS) / TURNS, out = size * (0.05f + 0.07f * static_cast<float>(t / TURNS % 3));
                    const glm::vec3 at = fork + glm::vec3(out * std::cos(turn), size * (0.05f * static_cast<float>(t / (TURNS * 3)) - 0.02f), out * std::sin(turn));
                    const float held = hold(around, at, size);
                    if (held > most) {
                        most = held;
                        best = {at, size};
                    }
                }
            }
            if (most > 0.0f) seats.push_back(best);
        }
        return seats;
    }

    std::optional<Nest> nestIn(const TreeSpecies &species, const TrunkForm &form, const float height, const uint32_t dice) {
        // of 1024 broadleaf trees, of conifers and of dead trees; in the last two only large birds build, and nothing hides it in the last
        constexpr uint32_t IN_CROWNS = 85, IN_CONIFERS = 41, IN_DEAD = 170;
        if (!carriesNests(species) || height < 5.0f) return std::nullopt;
        const bool large = largeNests(species);
        if ((dice & 1023u) >= (species.leafless ? IN_DEAD : large ? IN_CONIFERS : IN_CROWNS)) return std::nullopt;

        // where the crown begins, so that one sees it from below; the large ones in the top
        const float low = (large ? 0.55f : 0.25f) * height, high = (large ? 0.92f : 0.55f) * height;
        const auto fits = [&](const TrunkForm::Seat &seat) { return seat.at.y > low && seat.at.y < high; };
        const auto count = static_cast<uint32_t>(std::ranges::count_if(form.seats, fits));
        if (count == 0) return std::nullopt;
        uint32_t left = calc::finish_hash(dice) % count;
        const auto chosen = std::ranges::find_if(form.seats, [&](const TrunkForm::Seat &seat) { return fits(seat) && left-- == 0; });
        const uint32_t own = calc::finish_hash(dice ^ 0x5F356495u);
        return Nest{.at = chosen->at, .turn = 0.0061359f * static_cast<float>(own >> 10 & 1023u), .size = chosen->size, .variant = own >> 20 & 3u};
    }
} // namespace merutilm::biome
