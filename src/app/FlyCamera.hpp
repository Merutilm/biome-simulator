//
// Created by Claude Opus 5.5 on 2026-12-22.
//

#pragma once
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace merutilm::biome {

    struct FlyCamera {
        glm::dvec3 position = {0, 0, 0}; // world (m); rendering is camera-relative
        float yaw = 0;   // radians, 0 = +z
        float pitch = 0; // radians
        float fovY = glm::radians(55.0f);
        float nearPlane = 0.5f;
        float farPlane = 6000.0f;

        [[nodiscard]] glm::vec3 forward() const {
            return {std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw)};
        }

        void lookAt(const glm::dvec3 &target) {
            const glm::vec3 d = glm::normalize(glm::vec3(target - position));
            pitch = std::asin(d.y);
            yaw = std::atan2(d.x, d.z);
        }

        /** Rotation + projection only: the camera sits at the origin of the render space. */
        [[nodiscard]] glm::mat4 viewProjRelative(const float aspect) const {
            const glm::mat4 view = glm::lookAt(glm::vec3(0), forward(), glm::vec3(0, 1, 0));
            // explicit ZO: GLM_FORCE_DEPTH_ZERO_TO_ONE would be too late, vkh's pch already included glm
            glm::mat4 proj = glm::perspectiveRH_ZO(fovY, aspect, nearPlane, farPlane);
            proj[1][1] *= -1.0f; // Vulkan clip space: +y is down
            return proj * view;
        }
    };
} // namespace merutilm::biome
