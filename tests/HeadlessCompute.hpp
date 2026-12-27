//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#pragma once
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>
#include <vulkan/vulkan.h>

namespace merutilm::biome {

    /** Runs compute shaders without a window, one after the other, on buffers the CPU sees. For tests: throws std::runtime_error. */
    class HeadlessCompute {
    public:
        struct Buffer {
            VkBuffer handle = VK_NULL_HANDLE;
            VkDeviceMemory memory = VK_NULL_HANDLE;
            void *mapped = nullptr;
            VkDeviceSize size = 0;
        };

        struct Pipeline {
            VkShaderModule shader = VK_NULL_HANDLE;
            VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
            VkPipelineLayout layout = VK_NULL_HANDLE;
            VkPipeline handle = VK_NULL_HANDLE;
        };

    private:
        VkInstance instance = VK_NULL_HANDLE;
        VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
        VkDevice device = VK_NULL_HANDLE;
        VkQueue queue = VK_NULL_HANDLE;
        VkCommandPool commandPool = VK_NULL_HANDLE;
        VkCommandBuffer commands = VK_NULL_HANDLE;
        VkDescriptorPool descriptorPool = VK_NULL_HANDLE;
        VkFence done = VK_NULL_HANDLE;
        std::vector<Buffer> buffers = {};
        std::vector<Pipeline> pipelines = {};

    public:
        /** Takes the graphics card, or whatever the computer has. */
        HeadlessCompute();

        ~HeadlessCompute();

        HeadlessCompute(const HeadlessCompute &) = delete;
        HeadlessCompute &operator=(const HeadlessCompute &) = delete;
        HeadlessCompute(HeadlessCompute &&) = delete;
        HeadlessCompute &operator=(HeadlessCompute &&) = delete;

        /** Storage buffer, mapped all the time. It lives as long as this object. */
        Buffer createBuffer(VkDeviceSize size);

        /** bindings: numbers of the storage buffers in set 0. */
        Pipeline createPipeline(const std::filesystem::path &spirv, std::span<const uint32_t> bindings, uint32_t pushBytes);

        /** Runs the shader and waits for it. bound: one buffer for every binding, in the order of createPipeline. */
        void run(const Pipeline &pipeline, std::span<const uint32_t> bindings, std::span<const Buffer> bound, const void *push,
                 uint32_t pushBytes, VkExtent3D groups);

    private:
        static void check(VkResult result, const char *what);

        /** Memory type the CPU sees, cached if there is one: the results are read back. */
        [[nodiscard]] uint32_t memoryType(uint32_t allowed) const;
    };
} // namespace merutilm::biome
