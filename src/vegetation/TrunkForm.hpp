//
// Created by Claude Opus 5.6 on 2026-12-31.
//

#pragma once
#include <cmath>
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

        // [trees] RootFlare, points of the trunk, limbs, forks

    };
} // namespace merutilm::biome
