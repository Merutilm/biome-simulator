//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <cstddef>
#include <cstdint>
#include <glm/glm.hpp>

namespace merutilm::biome {

    enum class AnimalKind : uint32_t { BIRD, FISH, BUTTERFLY, BEE, DRAGONFLY, MOTH };
    inline constexpr size_t ANIMAL_KINDS = static_cast<size_t>(AnimalKind::MOTH) + 1;

    enum class BirdCall : uint32_t { NONE, SONG, HONK, GULL, EAGLE };

    /** A bird, a fish or an insect as it is drawn. */
    struct Animal {
        // its middle
        glm::dvec3 at = {};

        // m/s
        glm::vec3 velocity = {};

        // rad; yaw: direction of the head as FlyCamera::yaw, pitch: up, roll: to the right
        float yaw = 0;
        float pitch = 0;
        float roll = 0;

        // cycles of the wings or the tail
        float phase = 0;

        // 0 .. 1: gliding .. flapping, drifting .. swimming, sitting .. flying
        float effort = 0;
        float scale = 1;
        glm::vec3 colour = {};

        // insects: how it is coloured (animals.frag), and 0 .. 1 how far a sitting one holds its wings up
        uint32_t pattern = 0;
        float folded = 0;
        AnimalKind kind = AnimalKind::BIRD;
        BirdCall call = BirdCall::NONE;
    };
} // namespace merutilm::biome
