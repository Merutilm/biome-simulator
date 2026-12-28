//
// Created by Claude Opus 5.6 on 2026-12-29.
//

#pragma once
#include <glm/glm.hpp>

namespace merutilm::biome {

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

        // aside, up (m), yaw, pitch (rad)
        glm::vec4 swayed = {};

        // m, how far the knees gave way
        float dip = 0;

    public:
        /** m of this frame; wanted: m/s, horizontal. */
        [[nodiscard]] glm::dvec2 slide(const glm::dvec2 &wanted, bool airborne, float dt);

        /** What really became of it, at a wall for example (m/s). */
        void carry(const glm::dvec2 &reached) { velocity = reached; }

        /** speed: m/s, of the fall */
        void land(float speed);

        /** gait: Footsteps::getGait; speed: m/s; amount: 0 none, 1 as usual; yaw: of the camera */
        [[nodiscard]] Sway sway(double gait, float speed, bool onGround, float amount, float yaw, float dt);
    };
} // namespace merutilm::biome
