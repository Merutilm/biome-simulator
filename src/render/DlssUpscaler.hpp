//
// Created by Claude Opus 5.5 on 2026-12-24.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <vulkan/vulkan.h>

namespace merutilm::biome {

    /**
     * NVIDIA DLSS Super Resolution through NGX (Vulkan). Built only with -DBIOME_SIM_DLSS=ON and the DLSS SDK
     * (BIOME_SIM_DLSS_SDK); otherwise every call is a no-op and available() is false, and TAAU is used.
     * Inputs (internal resolution): HDR colour, depth, motion vectors (UV units, scaled by the input size), jitter.
     * Output: the TAA image (output resolution, storage usage, GENERAL layout during the evaluation).
     */
    class DlssUpscaler {
        struct Impl;
        std::unique_ptr<Impl> impl;

    public:
        struct Image {
            VkImage image = VK_NULL_HANDLE;
            VkImageView view = VK_NULL_HANDLE;
            VkFormat format = VK_FORMAT_UNDEFINED;
            VkExtent2D extent = {};
        };

        struct EvaluateInfo {
            Image color, depth, motion, output;
            float jitterPixelsX = 0, jitterPixelsY = 0; // input pixels
            bool reset = false;
        };

        /** NGX DLSS quality modes, and the internal / output ratio each uses. */
        enum class Quality : uint32_t { QUALITY, BALANCED, PERFORMANCE };
        static float renderScaleOf(Quality q) { return q == Quality::QUALITY ? 0.667f : q == Quality::BALANCED ? 0.58f : 0.5f; }

        /** Device extensions NGX needs (pass them as optional device extensions). Empty without the SDK. */
        static std::vector<const char *> requiredDeviceExtensions();

        DlssUpscaler();
        ~DlssUpscaler();
        DlssUpscaler(const DlssUpscaler &) = delete;
        DlssUpscaler &operator=(const DlssUpscaler &) = delete;

        /** Initializes NGX; false (with a reason) when the SDK is not built in, the driver lacks DLSS or the GPU is not RTX. */
        bool init(VkInstance instance, VkPhysicalDevice physicalDevice, VkDevice device,
                  const std::vector<const char *> &enabledDeviceExtensions);
        [[nodiscard]] bool available() const;

        /** In words, for the menu. */
        [[nodiscard]] std::string status() const;

        /** (Re)creates the feature when the sizes or the mode change; records into cmd. */
        bool prepare(VkCommandBuffer cmd, VkExtent2D input, VkExtent2D output, Quality quality);
        /** Records the evaluation. Inputs must be in SHADER_READ_ONLY_OPTIMAL, the output in GENERAL. */
        bool evaluate(VkCommandBuffer cmd, const EvaluateInfo &info);
        void shutdown();
    };
} // namespace merutilm::biome
