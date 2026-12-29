//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-27.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#include "render/DlssUpscaler.hpp"
#include "BiomeSimApp.hpp"

int main() {
    using namespace merutilm;

    VkPhysicalDeviceVulkan11Features vulkan11 = {};
    vulkan11.storageBuffer16BitAccess = VK_TRUE; // uint16 terrain indices written by the extract compute pass
    VkPhysicalDeviceVulkan12Features vulkan12 = {};
    vulkan12.bufferDeviceAddress = VK_TRUE;  // VMA is created with BUFFER_DEVICE_ADDRESS (needed by the BLAS work)
    vulkan12.timelineSemaphore = VK_TRUE;    // async compute (P1)
    vulkan12.drawIndirectCount = VK_TRUE;    // GPU-driven chunk draws
    VkPhysicalDeviceAccelerationStructureFeaturesKHR accelerationStructure = {};
    accelerationStructure.accelerationStructure = VK_TRUE; // terrain BLAS / TLAS
    VkPhysicalDeviceRayQueryFeaturesKHR rayQuery = {};
    rayQuery.rayQuery = VK_TRUE;                           // inline shadow rays in the fragment shader

    vkh::Application::start<biome::BiomeSimApp>(
            {.version = VK_API_VERSION_1_3,
             .instanceExtensions = {},
             .deviceExtensions = {VK_KHR_SWAPCHAIN_EXTENSION_NAME, VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME,
                                  VK_KHR_RAY_QUERY_EXTENSION_NAME, VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME},
             .deviceFeatures = {.vulkan11 = vulkan11,
                                .vulkan12 = vulkan12,
                                .accelerationStructure = accelerationStructure,
                                .rayQuery = rayQuery},
             // discrete first (RTX 3050 laptop); CPU = lavapipe, only so the demo also runs without a GPU
             .acceptedDeviceTypes = {VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU, VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU,
                                     VK_PHYSICAL_DEVICE_TYPE_CPU},
             // exportable buffers (vulkan-helper BufferInitInfo::exportHandleTypes) when the driver has it
             // + the extensions NGX needs for DLSS (empty unless built with BIOME_SIM_DLSS)
             .optionalDeviceExtensions =
                     [] {
                         std::vector<const char *> e = {VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME};
                         for (const char *x: merutilm::biome::DlssUpscaler::requiredDeviceExtensions()) e.push_back(x);
                         return e;
                     }(),
             .presentThread = true},
            {.framerate = 60,
             .name = "biome-sim",
             .icon = "",
             .widthInfo = {.min = 640, .max = GLFW_DONT_CARE, .first = 1920},
             .heightInfo = {.min = 360, .max = GLFW_DONT_CARE, .first = 1080},
             .resizable = true,
             .filedrop = false});
    return 0;
}
