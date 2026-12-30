//
// Created by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "MapLayer.hpp"

#include <algorithm>
#include <cstdint>

namespace merutilm::biome {

    MapLayer::MapLayer(const glm::ivec2 origin, const glm::ivec2 side) :
        origin(origin), side(side), slots(static_cast<size_t>(side.x) * static_cast<size_t>(side.y)) {}

    void MapLayer::prepare(const double newTexel, const uint32_t newSeed, const MapContent &newContent) {
        if (texel == newTexel && seed == newSeed && content == newContent) return;
        texel = newTexel;
        seed = newSeed;
        content = newContent;
        std::ranges::fill(slots, Slot{});
    }

    void MapLayer::cover(const MapArea &area) {
        const double width = TILE * texel;
        first = glm::ivec2(glm::floor(area.corner / width));
        const glm::dvec2 end = area.corner + area.window * area.metresPerPixel;
        last = glm::min(glm::ivec2(glm::ceil(end / width)) - 1, first + side - 1);
    }

    bool MapLayer::complete() const {
        for (int32_t z = first.y; z <= last.y; ++z) {
            for (int32_t x = first.x; x <= last.x; ++x) {
                const Slot &slot = slots[slotOf({x, z})];
                if (!slot.filled || slot.tile != glm::ivec2(x, z)) return false;
            }
        }
        return texel > 0;
    }

    void MapLayer::plan(const size_t most, const double detail, const DrainageBuffer &net, const uint32_t netVersion,
                        std::vector<WorldMapPush> &out) {
        struct Wanted {
            glm::ivec2 tile;
            bool missing;
            int32_t distance;
        };
        std::vector<Wanted> wanted;
        for (int32_t z = first.y; z <= last.y; ++z) {
            for (int32_t x = first.x; x <= last.x; ++x) {
                const glm::ivec2 tile = {x, z};
                const Slot &slot = slots[slotOf(tile)];
                const bool missing = !slot.filled || slot.tile != tile;
                if (!missing && (slot.settled || slot.netVersion == netVersion)) continue;

                // twice the distance to the middle: whole numbers
                const glm::ivec2 away = 2 * tile - first - last;
                wanted.push_back({tile, missing, away.x * away.x + away.y * away.y});
            }
        }
        const size_t count = std::min(most, wanted.size());
        std::ranges::partial_sort(wanted, wanted.begin() + static_cast<std::ptrdiff_t>(count), [](const Wanted &a, const Wanted &b) {
            return a.missing != b.missing ? a.missing : a.distance < b.distance;
        });
        wanted.resize(count);
        for (const Wanted &w: wanted) {
            const size_t index = slotOf(w.tile);
            const double width = TILE * texel;
            const glm::dvec2 corner = glm::dvec2(w.tile) * width;
            slots[index] = {.tile = w.tile,
                            .filled = true,
                            .settled = detail > DrainageBuffer::MAP_DETAIL || net.holds(glm::vec2(corner), glm::vec2(corner + width), seed),
                            .netVersion = netVersion};
            const glm::ivec2 place = {static_cast<int32_t>(index) % side.x, static_cast<int32_t>(index) / side.x};
            out.push_back({.corner = glm::vec2(corner),
                           .texel = static_cast<float>(texel),
                           .seed = seed,
                           .target = origin + place * TILE,
                           .detail = static_cast<float>(detail),
                           .level = content.level});
        }
    }

    void MapLayer::appendQuads(const MapArea &area, const glm::vec2 pictureSize, std::vector<MapQuad> &out) const {
        const double pixels = TILE * texel / area.metresPerPixel;
        const glm::dvec2 corner = area.corner / area.metresPerPixel;

        // a scaled tile must not mix with what lies beside the layer in the picture
        const float inset = texel == area.metresPerPixel ? 0.0f : 0.5f;
        const glm::vec2 lowest = glm::vec2(origin) + inset;
        const glm::vec2 highest = glm::vec2(origin + side * TILE) - inset;
        for (size_t i = 0; i < slots.size(); ++i) {
            const glm::dvec2 from = glm::dvec2(slots[i].tile) * pixels - corner;
            const glm::dvec2 to = glm::dvec2(slots[i].tile + 1) * pixels - corner;
            const bool visible = slots[i].filled && to.x > 0 && to.y > 0 && from.x < area.window.x && from.y < area.window.y;
            if (visible) {
                const glm::ivec2 place = {static_cast<int32_t>(i) % side.x, static_cast<int32_t>(i) / side.x};
                const auto texels = glm::vec2(origin + place * TILE);
                out.push_back({.from = glm::vec2(from),
                               .to = glm::vec2(to),
                               .uvFrom = glm::max(texels, lowest) / pictureSize,
                               .uvTo = glm::min(texels + static_cast<float>(TILE), highest) / pictureSize});
            }
        }
    }

    size_t MapLayer::slotOf(const glm::ivec2 tile) const {
        const glm::ivec2 place = ((tile % side) + side) % side;
        return static_cast<size_t>(place.y) * static_cast<size_t>(side.x) + static_cast<size_t>(place.x);
    }
} // namespace merutilm::biome
