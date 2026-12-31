//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <cmath>
#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>

/** Dew and frost of clear nights, as rime.glsl has them. */
namespace merutilm::biome::calc {

    /** 0 .. 1, how much has fallen in this night: from the evening on, dried after the sun has risen. sun: unit vector toward it */
    inline float rime_fall(const glm::vec3 sun) {
        if (sun.y > 0.6f) return 0.0f;
        float hour = 6.0f + std::atan2(sun.y / 0.85f, sun.x) * (12.0f / glm::pi<float>());
        if (hour < 12.0f) hour += 24.0f;
        return glm::smoothstep(19.5f, 28.0f, hour) * (1.0f - glm::smoothstep(30.7f, 32.8f, hour));
    }

    /** 0 .. 1, whether clouds keep the ground warm. storm: WeatherCycle::getLevel */
    inline float rime_clouds(const float storm) { return glm::smoothstep(0.15f, 0.5f, storm); }

    /** x: dew, y: frost, 0 .. 1 each. temperature: BiomeSample, moisture: its humidity, less under trees; cloudy: rime_clouds */
    inline glm::vec2 rime_at(const float temperature, const float moisture, const float fall, const float cloudy) {
        const float night = temperature - glm::mix(9.0f, 5.0f, moisture) * (1.0f - 0.8f * cloudy);
        const float frozen = 1.0f - glm::smoothstep(-1.5f, 1.0f, night);
        return fall * (1.0f - cloudy) * glm::vec2(glm::smoothstep(0.30f, 0.55f, moisture) * (1.0f - frozen), glm::smoothstep(0.12f, 0.35f, moisture) * frozen);
    }
} // namespace merutilm::biome::calc
