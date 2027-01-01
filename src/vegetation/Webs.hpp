//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <vector>
#include <glm/glm.hpp>
#include "NearCards.hpp"

namespace merutilm::biome {

    /** The orb web of a spider: a flat thing, its threads are drawn by wisps.frag. */
    struct Web {
        // the hub, m
        glm::dvec3 at;

        // unit vectors in the plane of the web
        glm::vec3 across;
        glm::vec3 up;

        // m, of the spiral
        float radius;

        // 0 .. 1, its own form
        float dice;

        // stretched between leaves: a gale tears it, and dew falls on it
        bool outside;

        // where the threads end that hold it, across and up from the hub in radii; 0: there is none. Empty: at the next timber, stone or wall
        std::optional<std::array<glm::vec2, 5>> ends = std::nullopt;
    };

    /** A shrub as it stands in the world. */
    struct WebShrub {
        glm::dvec3 foot;
        float yaw;
        float scale;
        float stretch;

        // m, of its mesh
        float height;
        float radius;
    };

    /** As far as webs are seen (m): dry ones, and in the morning those with drops on them. */
    static constexpr float WEB_REACH = 5.0f;
    static constexpr float DEW_WEB_REACH = 8.0f;

    /** Whether a spider has built in this shrub at all; few of them have a web. dice: a number of its own */
    bool carriesWeb(const WebShrub &shrub, uint32_t dice);

    /** Where it has: each thread ends in a leaf. Nothing if no place between the leaves holds a web. */
    std::optional<Web> webInShrub(const WebShrub &shrub, const std::vector<NearCards::Card> &leaves, uint32_t dice);

    /** Between a post and the cap of a frame of a mine (TreeGenerator, buildFrame). */
    std::optional<Web> webInFrame(const glm::dvec3 &foot, float yaw, uint32_t dice);

    /** Under a stone that lies across two others: gap: m, from its middle to the side of the stone it lies on. */
    std::optional<Web> webUnderLintel(const glm::dvec3 &foot, float yaw, float gap, uint32_t dice);
} // namespace merutilm::biome
