//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "NestPlacement.hpp"

#include <algorithm>
#include <cmath>
#include "terrain/Density.hpp"

namespace merutilm::biome {

    std::optional<Nest> nestIn(const TreeSpecies &species, const TrunkForm &form, const float height, const uint32_t dice) {
        // of 1024 broadleaf trees, of conifers and of dead trees; in the last two only large birds build, and nothing hides it in the last
        constexpr uint32_t IN_CROWNS = 85, IN_CONIFERS = 41, IN_DEAD = 170;
        if (species.archetype != TreeArchetype::SPACE_COLONIZATION || species.understory || height < 5.0f) return std::nullopt;
        const bool large = species.needleLeaves || species.leafless;
        if ((dice & 1023u) >= (species.leafless ? IN_DEAD : large ? IN_CONIFERS : IN_CROWNS)) return std::nullopt;

        // where the crown begins, so that one sees it from below; the large ones in the top
        const float low = (large ? 0.55f : 0.25f) * height, high = (large ? 0.92f : 0.55f) * height;
        const auto fits = [&](const TrunkForm::Point &fork) { return fork.at.y > low && fork.at.y < high; };
        const auto count = static_cast<uint32_t>(std::ranges::count_if(form.forks, fits));
        if (count == 0) return std::nullopt;
        uint32_t left = calc::finish_hash(dice) % count;
        const auto chosen = std::ranges::find_if(form.forks, [&](const TrunkForm::Point &fork) { return fits(fork) && left-- == 0; });
        const uint32_t own = calc::finish_hash(dice ^ 0x5F356495u);
        const float luck = static_cast<float>(own & 1023u) / 1023.0f, size = large ? glm::mix(1.6f, 2.1f, luck) : glm::mix(0.70f, 1.10f, luck);

        // it leans on the stem, which may go on upward, and reaches down between the branches
        const float way = 0.0061359f * static_cast<float>(own >> 10 & 1023u), beside = 0.115f * size + 0.7f * chosen->radius;
        return Nest{.at = chosen->at + glm::vec3(beside * std::cos(way), 0.3f * chosen->radius - 0.02f * size, beside * std::sin(way)), .turn = way, .size = size, .variant = own >> 20 & 3u};
    }
} // namespace merutilm::biome
