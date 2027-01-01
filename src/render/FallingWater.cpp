//
// Created by Claude Opus 5.6 on 2026-12-27.
//

#include "FallingWater.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include "terrain/Breakers.hpp"
#include "terrain/Density.hpp"
#include "terrain/Waterfalls.hpp"

namespace merutilm::biome {

    FallingWater *FallingWater::current = nullptr;

    FallingWater::FallingWater(vkh::Engine &engine) : core(engine.getCore()) {
        buffer = vkh::BufferContext::createContext(
                core, {.size = sizeof(Place) * STRIDE * LISTS,
                       .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                       .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT});
        vkh::BufferContext::mapMemory(core, buffer);
        std::memset(buffer.mappedMemory, 0, sizeof(Place) * STRIDE * LISTS);
        current = this;
    }

    FallingWater::~FallingWater() {
        vkh::BufferContext::destroyContext(core, buffer);
        if (current == this) current = nullptr;
    }

    FallingWater &FallingWater::get() {
        if (current == nullptr) throw std::runtime_error("FallingWater not created");
        return *current;
    }

    void FallingWater::update(const uint32_t seed, const glm::vec2 camera, const float sea, const float waves, const std::span<const Place> snow,
                              const std::span<const Place> rings) {
        constexpr float STEP = 60.0f;
        if (pending.valid() && pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready) found = pending.get();
        if (!pending.valid() && (!searched || searchedSeed != seed || glm::distance(camera, searchedAt) >= STEP)) {
            searched = true;
            searchedSeed = seed;
            searchedAt = camera;
            pending = std::async(std::launch::async, search, seed, camera);
        }
        list = (list + 1) % LISTS;
        const uint32_t ringing = std::min(static_cast<uint32_t>(rings.size()), MAX_RINGS);
        const Place header = {.lip = {static_cast<float>(getFalls()), static_cast<float>(getSurf()), sea, waves}, .direction = {static_cast<float>(ringing), 0.0f, 0.0f, 0.0f}};
        auto *target = static_cast<Place *>(static_cast<void *>(buffer.mappedMemory)) + STRIDE * list;
        target[0] = header;
        std::ranges::copy(found.places, target + 1);
        snowFalls = std::min(static_cast<uint32_t>(snow.size()), MAX_SNOW);
        std::ranges::copy(snow.first(snowFalls), target + 1 + MAX_PLACES);
        std::ranges::copy(rings.first(ringing), target + 1 + MAX_PLACES + MAX_SNOW);
    }

    FallingWater::Found FallingWater::search(const uint32_t seed, const glm::vec2 camera) {
        constexpr float FALL_DISTANCE = 2000.0f;
        std::vector<Place> places;
        for (const Waterfall &fall: waterfallsNear(seed, camera, FALL_DISTANCE)) {

            // falling water freezes later than a pond: from -5 degC on (LAKE_FREEZES), all of it below -11 degC
            const float air = calc::climate_temperature_sea(fall.lip, seed) - 0.0065f * std::max(fall.upper, 0.0f);
            const float frozen = glm::smoothstep(5.0f, 11.0f, -air);
            places.push_back({.lip = {fall.lip.x, fall.upper, fall.lip.y, fall.halfWidth},
                              .direction = {fall.upstream.x, fall.upstream.y, fall.lower, -frozen}});
        }
        std::vector<Place> breakers = findSurf(seed, camera);

        // the nearest of each kind, drawn from the farthest on: they are blended
        const auto keep = [camera](std::vector<Place> &some, const size_t most) {
            std::ranges::sort(some, {}, [camera](const Place &place) { return glm::distance(glm::vec2(place.lip.x, place.lip.z), camera); });
            if (some.size() > most) some.resize(most);
            std::ranges::reverse(some);
        };
        keep(places, MAX_FALLS);
        const auto falls = static_cast<uint32_t>(places.size());
        keep(breakers, MAX_PLACES - falls);
        places.insert(places.end(), breakers.begin(), breakers.end());
        return {.places = std::move(places), .falls = falls};
    }

    std::vector<FallingWater::Place> FallingWater::findSurf(const uint32_t seed, const glm::vec2 camera) {
        std::vector<Place> places;
        constexpr int32_t RINGS = 10;
        constexpr float SPACING = 30.0f, WALL = 16.0f;
        const glm::vec2 middle = glm::floor(camera / SPACING);
        for (int32_t k = 0; k < (2 * RINGS + 1) * (2 * RINGS + 1); ++k) {
            const glm::vec2 xz = (middle + glm::vec2(k % (2 * RINGS + 1) - RINGS, k / (2 * RINGS + 1) - RINGS)) * SPACING;
            const calc::Cliff cliff = calc::terrain_column(xz, seed).cliff;
            const bool inSea = !cliff.fall && cliff.rise > 15.0f && cliff.low < -2.0f && std::abs(cliff.line.distance) < SPACING;

            // nor does the ice of a frozen sea fly up
            if (!inSea || calc::shore_thaw(calc::climate_temperature_sea(xz, seed)) < 0.5f) continue;
            const glm::vec2 inward = cliff.line.inward, line = xz - inward * cliff.line.distance;

            // the wall leans in and out: its face at the water
            float face = -WALL;
            while (face < WALL && calc::rock_density(calc::terrain_column(line + inward * face, seed), 0.5f, seed) <= 0.0f) face += 0.5f;
            const glm::vec2 at = line + inward * face;
            const bool known = std::ranges::any_of(places, [&](const Place &other) { return glm::distance(glm::vec2(other.lip.x, other.lip.z), at) < 25.0f; });
            if (face < WALL && !known) places.push_back({.lip = {at.x, 0.0f, at.y, 16.0f}, .direction = {inward.x, inward.y, cliff.low, 1.0f}});
        }
        return places;
    }
} // namespace merutilm::biome
