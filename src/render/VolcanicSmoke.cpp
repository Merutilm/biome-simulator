//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "VolcanicSmoke.hpp"

#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace merutilm::biome {

    VolcanicSmoke *VolcanicSmoke::current = nullptr;

    VolcanicSmoke::VolcanicSmoke(vkh::Engine &engine) : plumes(engine.getCore(), MAX_PLUMES, sizeof(Header)) { current = this; }

    VolcanicSmoke::~VolcanicSmoke() {
        if (current == this) current = nullptr;
    }

    VolcanicSmoke &VolcanicSmoke::get() {
        if (current == nullptr) throw std::runtime_error("VolcanicSmoke not created");
        return *current;
    }

    void VolcanicSmoke::update(const uint32_t seed, const glm::vec2 camera) {
        constexpr float STEP = 1500.0f;
        if (pending.valid() && pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready) write(pending.get());
        if (!pending.valid() && (!searched || searchedSeed != seed || glm::distance(camera, searchedAt) >= STEP)) {
            searched = true;
            searchedSeed = seed;
            searchedAt = camera;
            pending = std::async(std::launch::async, allPlumesNear, seed, camera, DISTANCE, static_cast<size_t>(MAX_PLUMES));
        }
    }

    void VolcanicSmoke::write(const std::vector<SmokePlume> &found) {
        std::ranges::copy(found, plumes.next().begin());
        plumes.header<Header>() = {.list = plumes.getList(), .count = static_cast<uint32_t>(found.size()), .unused = {}};
    }
} // namespace merutilm::biome
