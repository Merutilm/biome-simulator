//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#include "NearCards.hpp"

#include <algorithm>
#include <map>
#include <tuple>

namespace merutilm::biome {

    NearCards::NearCards(const VegetationMesh &mesh) {
        std::map<std::tuple<int32_t, int32_t, int32_t>, std::vector<Card>> grid;
        for (uint32_t i = 0; i + 3 < mesh.vertices.size(); ++i) {
            const uint32_t packed = mesh.vertices[i].packed;
            if (packed >> 30 != static_cast<uint32_t>(VegetationMaterial::LEAF) || (packed >> 28 & 3u) == 3u || (packed >> 26 & 3u) != 0u) continue;
            const glm::vec3 a = mesh.vertices[i].position, c = mesh.vertices[i + 2].position, d = mesh.vertices[i + 3].position;
            const Card card = {.centre = 0.5f * (a + c), .length = glm::distance(a, d), .first = i};
            const glm::ivec3 cell = glm::ivec3(glm::floor(card.centre));
            grid[{cell.x, cell.y, cell.z}].push_back(card);
        }
        for (const auto &[key, inside]: grid) {
            const auto &[x, y, z] = key;
            Cell cell = {.centre = glm::vec3(x, y, z) + 0.5f, .radius = 0, .longest = 0, .begin = static_cast<uint32_t>(cards.size()), .end = 0};
            for (const Card &card: inside) {
                cell.radius = std::max(cell.radius, glm::distance(cell.centre, card.centre));
                cell.longest = std::max(cell.longest, card.length);
                cards.push_back(card);
            }
            cell.end = static_cast<uint32_t>(cards.size());
            cells.push_back(cell);
        }
    }

    void NearCards::within(const glm::vec3 &eye, const float reach, std::vector<Near> &out) const {
        for (const Cell &cell: cells) {
            if (glm::distance(eye, cell.centre) - cell.radius >= reach * cell.longest) continue;
            for (uint32_t i = cell.begin; i < cell.end; ++i) {
                const float lengths = glm::distance(eye, cards[i].centre) / cards[i].length;
                if (lengths < reach) out.push_back({cards[i], lengths});
            }
        }
    }

    float NearCards::longest() const {
        float most = 0;
        for (const Cell &cell: cells) most = std::max(most, cell.longest);
        return most;
    }
} // namespace merutilm::biome
