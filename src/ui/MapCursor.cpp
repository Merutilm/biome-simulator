//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "MapCursor.hpp"

#include <chrono>

namespace merutilm::biome::ui {

    const std::optional<MapPlace> &MapCursor::follow(const glm::vec2 xz, const uint32_t seed, const bool rivers) {
        if (pending.valid() && pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready) latest = pending.get();
        const bool moved = !latest || latest->xz != xz || latest->seed != seed;
        if (!pending.valid() && moved) pending = std::async(std::launch::async, read, xz, seed, rivers);
        return latest;
    }

    MapPlace MapCursor::read(const glm::vec2 xz, const uint32_t seed, const bool rivers) {
        float mountain;
        const float height = rivers ? calc::surface_height(xz.x, xz.y, seed) : calc::base_height_dry(xz, seed, &mountain);
        return {.xz = xz, .seed = seed, .height = height, .biome = climate::sample(xz, height, 1.0f, seed).primary};
    }
} // namespace merutilm::biome::ui
