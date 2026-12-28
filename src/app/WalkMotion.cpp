//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#include "WalkMotion.hpp"

#include <algorithm>
#include <cmath>

namespace merutilm::biome {

    glm::dvec2 WalkMotion::slide(const glm::dvec2 &wanted, const double seconds, const bool airborne, const float dt) {
        // stopping takes half as long as starting; in the air there is little to push against
        constexpr double BRAKING = 2.0, FLOATING = 0.35;
        const double fastest = std::max(glm::length(wanted), glm::length(velocity));
        const bool stops = glm::length(wanted) < 0.01;
        if (!stops) push = fastest / std::max(seconds, 0.01);
        const double change = push * (stops ? BRAKING : 1.0) * (airborne ? FLOATING : 1.0);
        const glm::dvec2 before = velocity, missing = wanted - before;
        const double far = glm::length(missing);

        // s of this frame until the speed is reached
        const double until = far > change * dt ? static_cast<double>(dt) : far / std::max(change, 1e-9);
        velocity = far > change * dt ? before + missing / far * (change * dt) : wanted;
        return 0.5 * (before + velocity) * until + wanted * (static_cast<double>(dt) - until);
    }

    void WalkMotion::land(const float speed) { dip = std::max(dip, 0.16f * std::min(speed / 9.0f, 1.6f)); }

    WalkMotion::Sway WalkMotion::sway(const double gait, const float speed, const bool onGround, const float amount, const float yaw, const float dt) {
        const float strength = onGround ? glm::smoothstep(0.5f, 9.0f, speed) * (1.0f + 0.6f * glm::smoothstep(14.0f, 48.0f, speed)) : 0.0f;

        // lowest when a foot comes down, and over to the other side with each step
        const auto phase = static_cast<float>(6.283185307 * (gait * 0.5 - std::floor(gait * 0.5)));
        const float down = 0.5f + 0.5f * std::cos(2.0f * phase), aside = std::sin(phase);
        const glm::vec4 target = amount * (strength * glm::vec4(0.035f * aside, -0.060f * down, 0.0022f * aside, -0.0045f * down) +
                                           glm::vec4(0.0f, -dip, 0.0f, -0.06f * dip));
        dip *= std::exp(-dt / 0.13f);
        swayed += (target - swayed) * (1.0f - std::exp(-dt / 0.045f));

        // to the right of the camera
        const glm::dvec3 right = {-std::cos(yaw), 0.0, std::sin(yaw)};
        return {.offset = right * static_cast<double>(swayed.x) + glm::dvec3(0.0, swayed.y, 0.0), .yaw = swayed.z, .pitch = swayed.w};
    }
} // namespace merutilm::biome
