//
// Created by Claude Opus 5.6 on 2027-01-01.
//

#include "ShoreWater.hpp"

#include <chrono>
#include "WeatherCycle.hpp"

namespace merutilm::biome {

    void ShoreWater::update(const double time, const float sea, const bool sunny, const glm::vec2 camera, const uint32_t seed) {
        this->time = time;
        this->sea = sea;
        if (glm::distance(camera, last) > WeatherCycle::JUMPED) breakers.leave();
        last = camera;
        breakers.update(time, sea, sunny, calc::shore_thaw(calc::climate_temperature_sea(camera, seed)));
    }

    float ShoreWater::heightAt(const calc::TerrainColumn &column, const float ground, const uint32_t seed) {
        // m, higher up no wave gets, and nothing breaks over deep water or at the foot of a cliff
        constexpr float HIGHEST = 4.5f, DEEPEST = 20.0f, CLIFF = 15.0f;
        if (ground > HIGHEST || column.height < -DEEPEST || column.cliff.rise > CLIFF) return 0.0f;

        // shoreAtRiver
        const float beside = column.water.kind == calc::InlandWater::NONE ? 1.0f : 1.0f - glm::smoothstep(0.2f, 0.6f, column.water.weight);
        const float left = beside * calc::shore_thaw(calc::climate_temperature_sea(column.xz, seed));
        if (left <= 0.0f) return 0.0f;
        const float climb = ground > 0.0f ? climbAt(column.xz, ground, seed) : 0.0f;
        return left * calc::shore_height(column.xz, -column.height, ground, climb, static_cast<float>(time), breakers.getClock(), sea);
    }

    float ShoreWater::climbAt(const glm::vec2 xz, const float ground, const uint32_t seed) {
        // m, as far as the sand is about the same
        constexpr float NEAR = 1.0f, FAR = 4.0f;
        if (search.valid() && search.wait_for(std::chrono::seconds(0)) == std::future_status::ready) known = search.get();
        const float away = glm::distance(xz, known.at);
        if (away > NEAR && !search.valid() && ground < 1.3f * calc::shore_reach(sea)) {
            search = std::async(std::launch::async, [xz, ground, seed] { return Climb{.at = xz, .ground = ground, .height = calc::shore_climb(xz, ground, seed)}; });
        }
        return away < FAR ? std::max(known.height + ground - known.ground, ground) : 99.0f;
    }
} // namespace merutilm::biome
