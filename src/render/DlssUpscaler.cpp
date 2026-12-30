//
// Created by Claude Opus 5.5 on 2026-12-24.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "DlssUpscaler.hpp"
#include "../localization/Localization.hpp"

#include <cstdint>
#include <cstdio>
#include <cstring>

#ifdef BIOME_SIM_DLSS
#include <nvsdk_ngx_helpers_vk.h>
#include <nvsdk_ngx_vk.h>
#endif

namespace merutilm::biome {

#ifdef BIOME_SIM_DLSS
    namespace {
        // NGX identifies an application without an NVIDIA application id by a project GUID
        constexpr const char *PROJECT_ID = "6d1f3b2a-8c4e-4f7a-9b21-5e0c7d9a4b13";
        constexpr const char *ENGINE_VERSION = "0.4";

        NVSDK_NGX_PerfQuality_Value toNgx(const DlssUpscaler::Quality q) {
            switch (q) {
                case DlssUpscaler::Quality::QUALITY: return NVSDK_NGX_PerfQuality_Value_MaxQuality;
                case DlssUpscaler::Quality::BALANCED: return NVSDK_NGX_PerfQuality_Value_Balanced;
                default: return NVSDK_NGX_PerfQuality_Value_MaxPerf;
            }
        }

        NVSDK_NGX_Resource_VK resource(const DlssUpscaler::Image &img, const bool readWrite, const bool depth) {
            const VkImageSubresourceRange range{.aspectMask = depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT,
                                                .baseMipLevel = 0, .levelCount = 1, .baseArrayLayer = 0, .layerCount = 1};
            return NVSDK_NGX_Create_ImageView_Resource_VK(img.view, img.image, range, img.format, img.extent.width,
                                                          img.extent.height, readWrite);
        }
    } // namespace

    struct DlssUpscaler::Impl {
        VkDevice device = VK_NULL_HANDLE;
        NVSDK_NGX_Parameter *params = nullptr;
        NVSDK_NGX_Handle *feature = nullptr;
        bool initialized = false;
        bool ok = false;
        TextKey status = TextKey::DLSS_NOT_STARTED;

        // the device lacks it (DLSS_NO_EXTENSION)
        std::string missingExtension;
        VkExtent2D input = {}, output = {};
        Quality quality = Quality::QUALITY;

        void releaseFeature() {
            if (feature != nullptr) NVSDK_NGX_VULKAN_ReleaseFeature(feature);
            feature = nullptr;
        }
    };

    std::vector<const char *> DlssUpscaler::requiredDeviceExtensions() {
        return {VK_NVX_BINARY_IMPORT_EXTENSION_NAME, VK_NVX_IMAGE_VIEW_HANDLE_EXTENSION_NAME,
                VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME};
    }

    DlssUpscaler::DlssUpscaler() : impl(std::make_unique<Impl>()) {}

    DlssUpscaler::~DlssUpscaler() { shutdown(); }

    bool DlssUpscaler::init(const VkInstance instance, const VkPhysicalDevice physicalDevice, const VkDevice device,
                            const std::vector<const char *> &enabledDeviceExtensions) {
        Impl &d = *impl;
        for (const char *required: requiredDeviceExtensions()) {
            bool found = false;
            for (const char *e: enabledDeviceExtensions) found |= std::strcmp(e, required) == 0;
            if (!found) {
                d.status = TextKey::DLSS_NO_EXTENSION;
                d.missingExtension = required;
                return false;
            }
        }
        const NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_Init_with_ProjectID(
                PROJECT_ID, NVSDK_NGX_ENGINE_TYPE_CUSTOM, ENGINE_VERSION, L".", instance, physicalDevice, device);
        if (NVSDK_NGX_FAILED(r)) {
            d.status = TextKey::DLSS_START_FAILED;
            return false;
        }
        d.initialized = true;
        d.device = device;
        if (NVSDK_NGX_FAILED(NVSDK_NGX_VULKAN_GetCapabilityParameters(&d.params))) {
            d.status = TextKey::DLSS_PARAMETERS_FAILED;
            return false;
        }
        int32_t dlssAvailable = 0;
        if (NVSDK_NGX_FAILED(d.params->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &dlssAvailable)) || !dlssAvailable) {
            d.status = TextKey::DLSS_UNSUPPORTED;
            return false;
        }
        d.ok = true;
        d.status = TextKey::DLSS_READY;
        return true;
    }

    bool DlssUpscaler::available() const { return impl->ok; }

    std::string DlssUpscaler::status() const { return Localization::format(impl->status, {{"extension", impl->missingExtension}}); }

    bool DlssUpscaler::prepare(const VkCommandBuffer cmd, const VkExtent2D input, const VkExtent2D output,
                               const Quality quality) {
        Impl &d = *impl;
        if (!d.ok) return false;
        if (d.feature != nullptr && d.input.width == input.width && d.input.height == input.height &&
            d.output.width == output.width && d.output.height == output.height && d.quality == quality) {
            return true;
        }
        d.releaseFeature();
        NVSDK_NGX_DLSS_Create_Params create{};
        create.Feature.InWidth = input.width;
        create.Feature.InHeight = input.height;
        create.Feature.InTargetWidth = output.width;
        create.Feature.InTargetHeight = output.height;
        create.Feature.InPerfQualityValue = toNgx(quality);
        // HDR linear input; motion vectors at the input resolution, computed from the unjittered positions
        create.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes;
        if (NVSDK_NGX_FAILED(NGX_VULKAN_CREATE_DLSS_EXT1(d.device, cmd, 1, 1, &d.feature, d.params, &create))) {
            d.feature = nullptr;
            d.status = TextKey::DLSS_FEATURE_FAILED;
            return false;
        }
        d.input = input;
        d.output = output;
        d.quality = quality;
        return true;
    }

    bool DlssUpscaler::evaluate(const VkCommandBuffer cmd, const EvaluateInfo &info) {
        Impl &d = *impl;
        if (!d.ok || d.feature == nullptr) return false;
        NVSDK_NGX_Resource_VK color = resource(info.color, false, false);
        NVSDK_NGX_Resource_VK depth = resource(info.depth, false, true);
        NVSDK_NGX_Resource_VK motion = resource(info.motion, false, false);
        NVSDK_NGX_Resource_VK output = resource(info.output, true, false);
        NVSDK_NGX_VK_DLSS_Eval_Params eval{};
        eval.Feature.pInColor = &color;
        eval.Feature.pInOutput = &output;
        eval.pInDepth = &depth;
        eval.pInMotionVectors = &motion;
        eval.InJitterOffsetX = info.jitterPixelsX;
        eval.InJitterOffsetY = info.jitterPixelsY;
        eval.InRenderSubrectDimensions = {info.color.extent.width, info.color.extent.height};
        eval.InReset = info.reset ? 1 : 0;
        eval.InMVScaleX = static_cast<float>(info.color.extent.width); // UV -> input pixels
        eval.InMVScaleY = static_cast<float>(info.color.extent.height);
        return !NVSDK_NGX_FAILED(NGX_VULKAN_EVALUATE_DLSS_EXT(cmd, d.feature, d.params, &eval));
    }

    void DlssUpscaler::shutdown() {
        Impl &d = *impl;
        d.releaseFeature();
        if (d.initialized) {
            NVSDK_NGX_VULKAN_Shutdown1(d.device);
            d.initialized = false;
        }
        d.ok = false;
    }
#else
    struct DlssUpscaler::Impl {};

    std::vector<const char *> DlssUpscaler::requiredDeviceExtensions() { return {}; }

    DlssUpscaler::DlssUpscaler() : impl(std::make_unique<Impl>()) {}

    DlssUpscaler::~DlssUpscaler() = default;

    bool DlssUpscaler::init(VkInstance, VkPhysicalDevice, VkDevice, const std::vector<const char *> &) { return false; }

    bool DlssUpscaler::available() const { return false; }

    std::string DlssUpscaler::status() const { return Localization::get(TextKey::DLSS_NOT_BUILT); }

    bool DlssUpscaler::prepare(VkCommandBuffer, VkExtent2D, VkExtent2D, Quality) { return false; }

    bool DlssUpscaler::evaluate(VkCommandBuffer, const EvaluateInfo &) { return false; }

    void DlssUpscaler::shutdown() {}
#endif
} // namespace merutilm::biome
