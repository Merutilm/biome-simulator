//
// Created by Claude Opus 5.6 on 2026-12-28.
//

#include "HeadlessCompute.hpp"

#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <string>

namespace merutilm::biome {

    HeadlessCompute::HeadlessCompute() {
        const VkApplicationInfo application = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_2};
        const VkInstanceCreateInfo instanceInfo = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &application};
        check(vkCreateInstance(&instanceInfo, nullptr, &instance), "vkCreateInstance");
        uint32_t count = 0;
        vkEnumeratePhysicalDevices(instance, &count, nullptr);
        std::vector<VkPhysicalDevice> devices(count);
        vkEnumeratePhysicalDevices(instance, &count, devices.data());
        if (devices.empty()) throw std::runtime_error("no Vulkan device");
        const auto discrete = std::ranges::find_if(devices, [](const VkPhysicalDevice d) {
            VkPhysicalDeviceProperties properties;
            vkGetPhysicalDeviceProperties(d, &properties);
            return properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
        });
        physicalDevice = discrete != devices.end() ? *discrete : devices.front();

        vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &count, nullptr);
        std::vector<VkQueueFamilyProperties> families(count);
        vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &count, families.data());
        const auto family = std::ranges::find_if(families, [](const VkQueueFamilyProperties &f) { return (f.queueFlags & VK_QUEUE_COMPUTE_BIT) != 0; });
        if (family == families.end()) throw std::runtime_error("no compute queue");
        const uint32_t familyIndex = static_cast<uint32_t>(family - families.begin());
        constexpr float PRIORITY = 1.0f;
        const VkDeviceQueueCreateInfo queueInfo = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
                                                   .queueFamilyIndex = familyIndex,
                                                   .queueCount = 1,
                                                   .pQueuePriorities = &PRIORITY};
        const VkDeviceCreateInfo deviceInfo = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &queueInfo};
        check(vkCreateDevice(physicalDevice, &deviceInfo, nullptr, &device), "vkCreateDevice");
        vkGetDeviceQueue(device, familyIndex, 0, &queue);

        const VkCommandPoolCreateInfo poolInfo = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                                  .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
                                                  .queueFamilyIndex = familyIndex};
        check(vkCreateCommandPool(device, &poolInfo, nullptr, &commandPool), "vkCreateCommandPool");
        const VkCommandBufferAllocateInfo commandInfo = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                                         .commandPool = commandPool,
                                                         .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
                                                         .commandBufferCount = 1};
        check(vkAllocateCommandBuffers(device, &commandInfo, &commands), "vkAllocateCommandBuffers");
        const VkDescriptorPoolSize size = {.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .descriptorCount = 16};
        const VkDescriptorPoolCreateInfo descriptorInfo = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                                           .maxSets = 1,
                                                           .poolSizeCount = 1,
                                                           .pPoolSizes = &size};
        check(vkCreateDescriptorPool(device, &descriptorInfo, nullptr, &descriptorPool), "vkCreateDescriptorPool");
        const VkFenceCreateInfo fenceInfo = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        check(vkCreateFence(device, &fenceInfo, nullptr, &done), "vkCreateFence");
    }

    HeadlessCompute::~HeadlessCompute() {
        if (device != VK_NULL_HANDLE) {
            vkDeviceWaitIdle(device);
            for (const Buffer &b: buffers) {
                vkDestroyBuffer(device, b.handle, nullptr);
                vkFreeMemory(device, b.memory, nullptr);
            }
            for (const Pipeline &p: pipelines) {
                vkDestroyPipeline(device, p.handle, nullptr);
                vkDestroyPipelineLayout(device, p.layout, nullptr);
                vkDestroyDescriptorSetLayout(device, p.setLayout, nullptr);
                vkDestroyShaderModule(device, p.shader, nullptr);
            }
            vkDestroyFence(device, done, nullptr);
            vkDestroyDescriptorPool(device, descriptorPool, nullptr);
            vkDestroyCommandPool(device, commandPool, nullptr);
            vkDestroyDevice(device, nullptr);
        }
        if (instance != VK_NULL_HANDLE) vkDestroyInstance(instance, nullptr);
    }

    HeadlessCompute::Buffer HeadlessCompute::createBuffer(const VkDeviceSize size) {
        Buffer &buffer = buffers.emplace_back();
        buffer.size = size;
        const VkBufferCreateInfo info = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
        check(vkCreateBuffer(device, &info, nullptr, &buffer.handle), "vkCreateBuffer");
        VkMemoryRequirements needs;
        vkGetBufferMemoryRequirements(device, buffer.handle, &needs);
        const VkMemoryAllocateInfo allocation = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                                 .allocationSize = needs.size,
                                                 .memoryTypeIndex = memoryType(needs.memoryTypeBits)};
        check(vkAllocateMemory(device, &allocation, nullptr, &buffer.memory), "vkAllocateMemory");
        check(vkBindBufferMemory(device, buffer.handle, buffer.memory, 0), "vkBindBufferMemory");
        check(vkMapMemory(device, buffer.memory, 0, VK_WHOLE_SIZE, 0, &buffer.mapped), "vkMapMemory");
        return buffer;
    }

    HeadlessCompute::Pipeline HeadlessCompute::createPipeline(const std::filesystem::path &spirv, const std::span<const uint32_t> bindings,
                                                              const uint32_t pushBytes) {
        std::ifstream file(spirv, std::ios::binary | std::ios::ate);
        if (!file) throw std::runtime_error("cannot read " + spirv.string());
        std::vector<uint32_t> code(static_cast<size_t>(file.tellg()) / sizeof(uint32_t));
        file.seekg(0);
        file.read(reinterpret_cast<char *>(code.data()), static_cast<std::streamsize>(code.size() * sizeof(uint32_t)));

        Pipeline &pipeline = pipelines.emplace_back();
        const VkShaderModuleCreateInfo moduleInfo = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                                                     .codeSize = code.size() * sizeof(uint32_t),
                                                     .pCode = code.data()};
        check(vkCreateShaderModule(device, &moduleInfo, nullptr, &pipeline.shader), "vkCreateShaderModule");
        std::vector<VkDescriptorSetLayoutBinding> layoutBindings;
        for (const uint32_t binding: bindings) {
            layoutBindings.push_back({.binding = binding,
                                      .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                                      .descriptorCount = 1,
                                      .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT});
        }
        const VkDescriptorSetLayoutCreateInfo setInfo = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
                                                         .bindingCount = static_cast<uint32_t>(layoutBindings.size()),
                                                         .pBindings = layoutBindings.data()};
        check(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &pipeline.setLayout), "vkCreateDescriptorSetLayout");
        const VkPushConstantRange range = {.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT, .offset = 0, .size = pushBytes};
        const VkPipelineLayoutCreateInfo layoutInfo = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                                       .setLayoutCount = 1,
                                                       .pSetLayouts = &pipeline.setLayout,
                                                       .pushConstantRangeCount = 1,
                                                       .pPushConstantRanges = &range};
        check(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &pipeline.layout), "vkCreatePipelineLayout");
        const VkComputePipelineCreateInfo info = {.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
                                                  .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                                                            .stage = VK_SHADER_STAGE_COMPUTE_BIT,
                                                            .module = pipeline.shader,
                                                            .pName = "main"},
                                                  .layout = pipeline.layout};
        check(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline.handle), "vkCreateComputePipelines");
        return pipeline;
    }

    void HeadlessCompute::run(const Pipeline &pipeline, const std::span<const uint32_t> bindings, const std::span<const Buffer> bound,
                              const void *push, const uint32_t pushBytes, const VkExtent3D groups) {
        check(vkResetDescriptorPool(device, descriptorPool, 0), "vkResetDescriptorPool");
        const VkDescriptorSetAllocateInfo setInfo = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                                     .descriptorPool = descriptorPool,
                                                     .descriptorSetCount = 1,
                                                     .pSetLayouts = &pipeline.setLayout};
        VkDescriptorSet set;
        check(vkAllocateDescriptorSets(device, &setInfo, &set), "vkAllocateDescriptorSets");
        for (size_t i = 0; i < bindings.size(); ++i) {
            const VkDescriptorBufferInfo buffer = {.buffer = bound[i].handle, .offset = 0, .range = VK_WHOLE_SIZE};
            const VkWriteDescriptorSet write = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                                                .dstSet = set,
                                                .dstBinding = bindings[i],
                                                .descriptorCount = 1,
                                                .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                                                .pBufferInfo = &buffer};
            vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
        }

        const VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
        check(vkBeginCommandBuffer(commands, &begin), "vkBeginCommandBuffer");
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline.handle);
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline.layout, 0, 1, &set, 0, nullptr);
        vkCmdPushConstants(commands, pipeline.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, pushBytes, push);
        vkCmdDispatch(commands, groups.width, groups.height, groups.depth);
        const VkMemoryBarrier toHost = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                                        .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
                                        .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &toHost, 0, nullptr, 0, nullptr);
        check(vkEndCommandBuffer(commands), "vkEndCommandBuffer");
        const VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &commands};
        check(vkQueueSubmit(queue, 1, &submit, done), "vkQueueSubmit");
        check(vkWaitForFences(device, 1, &done, VK_TRUE, UINT64_MAX), "vkWaitForFences");
        check(vkResetFences(device, 1, &done), "vkResetFences");
    }

    void HeadlessCompute::check(const VkResult result, const char *what) {
        if (result != VK_SUCCESS) throw std::runtime_error(std::string(what) + ": " + std::to_string(result));
    }

    uint32_t HeadlessCompute::memoryType(const uint32_t allowed) const {
        VkPhysicalDeviceMemoryProperties memory;
        vkGetPhysicalDeviceMemoryProperties(physicalDevice, &memory);
        constexpr VkMemoryPropertyFlags SEEN = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        uint32_t found = memory.memoryTypeCount;
        for (uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
            const VkMemoryPropertyFlags flags = memory.memoryTypes[i].propertyFlags;
            const bool fits = (allowed >> i & 1u) != 0 && (flags & SEEN) == SEEN;
            if (fits && (found == memory.memoryTypeCount || (flags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT) != 0)) found = i;
        }
        if (found == memory.memoryTypeCount) throw std::runtime_error("no memory both sides see");
        return found;
    }
} // namespace merutilm::biome
