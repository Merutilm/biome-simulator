//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>
#include <glm/glm.hpp>

namespace merutilm::biome {

    /**
     * Foot of a trunk: it widens toward the ground and runs out into a few roots, between them the bark folds in.
     * Factor on the radius at height y above the ground (trunk radius root) in the direction angle.
     */
    struct RootFlare {
        float root;
        float phase;
        bool lobes;

        [[nodiscard]] float reach() const { return 0.15f + 2.0f * root; }

        [[nodiscard]] float factor(const float y, const float angle) const {
            const float low = y > 0.0f ? std::exp(-y / reach()) : 1.0f - 0.4f * y / reach();
            const float wave = 0.5f + 0.5f * std::cos(5.0f * angle + phase + 1.3f * std::sin(angle + 2.0f * phase));

            // 0.4: the mean over the angle
            return 1.0f + 0.25f * low + 0.75f * low * std::sqrt(low) * (lobes ? std::pow(wave, 1.5f) : 0.4f);
        }

        /** Normal of the flared tube, radial and around: unit vectors at the angle, axis: up the trunk. */
        [[nodiscard]] glm::vec3 normal(const float y, const float angle, const float radius, const glm::vec3 radial,
                                       const glm::vec3 around, const glm::vec3 axis) const {
            constexpr float E = 0.02f;
            const float f = factor(y, angle);
            const float turn = (factor(y, angle + E) - factor(y, angle - E)) / (2.0f * E) / f;
            const float rise = (factor(y + E * root, angle) - factor(y - E * root, angle)) / (2.0f * E * root) * radius;
            return glm::normalize(radial - around * turn - axis * rise);
        }
    };

    /** Where the wood of a tree is, for what grows on it or lies at its foot. */
    struct TrunkForm {
        // radius of the thing at the ground (m), 0: unknown
        float foot = 0;

        struct Point {
            glm::vec3 at;
            float radius;
        };

        // the trunk from below the ground up, as far as it is thick
        std::vector<Point> trunk = {};

        // on boughs away from the trunk (radius above 5 cm)
        std::vector<Point> limbs = {};

        /** Where the branches hold a nest of a size without running through it (NestPlacement.hpp); at: the middle of its underside. */
        struct Seat {
            glm::vec3 at;
            float size;
        };
        std::vector<Seat> seats = {};

        // height of the lowest branch (m)
        float clear = 0;
        RootFlare flare = {0, 0, false};

        // rad: the direction that is angle 0 for the flare
        float flareTurn = 0;

        /** The axis of the trunk at a height, and its radius there toward an angle: direction (sin, 0, cos), as yawRotation turns +z. */
        [[nodiscard]] Point surface(const float y, const float angle) const {
            if (trunk.size() < 2) return {{0, y, 0}, 0};
            size_t k = 1;
            while (k + 1 < trunk.size() && trunk[k].at.y < y) ++k;
            const Point &low = trunk[k - 1], &high = trunk[k];
            const float t = glm::clamp((y - low.at.y) / std::max(high.at.y - low.at.y, 1e-4f), 0.0f, 1.0f);
            const float round = glm::mix(low.radius, high.radius, t);
            const bool foot = flare.root > 0.0f && y < 4.0f * flare.reach();

            // the flare counts its angle from flareTurn on, the other way round (buildWood)
            const float own = flareTurn - (1.5707963f - angle);
            return {glm::vec3(glm::mix(low.at.x, high.at.x, t), y, glm::mix(low.at.z, high.at.z, t)), foot ? round * flare.factor(y, own) : round};
        }

    };
} // namespace merutilm::biome
