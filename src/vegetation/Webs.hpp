//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <cstdint>
#include <optional>
#include <glm/glm.hpp>

namespace merutilm::biome {

    /** The orb web of a spider: a flat thing, its threads are drawn by wisps.frag. */
    struct Web {
        // the hub, m
        glm::dvec3 at;

        // unit vectors in the plane of the web
        glm::vec3 across;
        glm::vec3 up;

        // m, of the spiral; the threads that hold it reach half as far again
        float radius;

        // 0 .. 1, its own form
        float dice;

        // stretched between leaves: a gale tears it, and dew falls on it
        bool outside;
    };

    /** As far as webs are seen (m): dry ones, and in the morning those with drops on them. */
    static constexpr float WEB_REACH = 5.0f;
    static constexpr float DEW_WEB_REACH = 8.0f;

    /** Where a spider has built in this shrub, in the frame of the world; few of them have a web. height, radius: m, of the shrub; dice: a number of its own */
    std::optional<Web> webInShrub(const glm::dvec3 &foot, float yaw, float height, float radius, uint32_t dice);

    /** Between a post and the cap of a frame of a mine (TreeGenerator, buildFrame). */
    std::optional<Web> webInFrame(const glm::dvec3 &foot, float yaw, uint32_t dice);

    /** Under a stone that lies across two others: gap: m, from its middle to the side of the stone it lies on. */
    std::optional<Web> webUnderLintel(const glm::dvec3 &foot, float yaw, float gap, uint32_t dice);
} // namespace merutilm::biome
