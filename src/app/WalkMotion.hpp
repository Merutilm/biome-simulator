//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#pragma once
#include <glm/glm.hpp>

namespace merutilm::biome {

    /** A way to go on foot. */
    struct Gait {
        // times the speed of walking: WALK_SPEED, or SimSettings::Controls::moveSpeed while debugging
        float pace;

        // s from standing to the full speed
        double starting;

        // s between two steps that are heard
        double interval;
    };

    // m/s
    inline constexpr float WALK_SPEED = 6.0f;

    // Ctrl, no key, Shift
    inline constexpr Gait STROLL = {0.3f, 0.2, 0.5};
    inline constexpr Gait WALK = {1.0f, 0.6, 0.33};
    inline constexpr Gait RUN = {1.5f, 1.0, 0.25};

    /** The weight of whoever walks: speeds up and slides to a stop, and the head sways with the steps. */
    class WalkMotion {
    public:
        /** What the camera adds to its place and direction. */
        struct Sway {
            glm::dvec3 offset = {};
            float yaw = 0;
            float pitch = 0;
        };

    private:
        // m/s, horizontal
        glm::dvec2 velocity = {};

        // m/s^2, of the last pace: one stops as one started
        double push = 0;

        // aside, up (m), yaw, pitch (rad)
        glm::vec4 swayed = {};

        // m, how far the knees gave way
        float dip = 0;

    public:
        /** m of this frame. wanted: m/s, horizontal; seconds: from standing to that speed */
        [[nodiscard]] glm::dvec2 slide(const glm::dvec2 &wanted, double seconds, bool airborne, float dt);

        /** What really became of it, at a wall for example (m/s). */
        void carry(const glm::dvec2 &reached) { velocity = reached; }

        /** speed: m/s, of the fall */
        void land(float speed);

        /** gait: Footsteps::getGait; speed: m/s; amount: 0 none, 1 as usual; yaw: of the camera */
        [[nodiscard]] Sway sway(double gait, float speed, bool onGround, float amount, float yaw, float dt);
    };
} // namespace merutilm::biome
