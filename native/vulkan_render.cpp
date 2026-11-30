// SPDX-License-Identifier: MIT
#include "ib/software_render.hpp"

#include <vulkan/vulkan.h>

#include <algorithm>
#include <cstring>
#include <vector>

namespace ib::native {
namespace {

template<class T, class Create>
bool acquire(T& owned, Create create) {
    T result{};
    if (create(&result) != VK_SUCCESS) return false;
    owned = result;
    return true;
}

struct FrameResources {
    VkDevice device;
    VkBuffer buffer{};
    VkDeviceMemory memory{};
    VkCommandPool pool{};
    void* mapped = nullptr;

    ~FrameResources() {
        if (pool) vkDestroyCommandPool(device, pool, nullptr);
        if (mapped) vkUnmapMemory(device, memory);
        if (buffer) vkDestroyBuffer(device, buffer, nullptr);
        if (memory) vkFreeMemory(device, memory, nullptr);
    }
};

struct VulkanContext {
    VkInstance instance{};
    VkPhysicalDevice physical{};
    VkDevice device{};
    std::uint32_t family = 0;

    ~VulkanContext() { reset(); }

    void reset() {
        if (device) vkDestroyDevice(device, nullptr);
        if (instance) vkDestroyInstance(instance, nullptr);
        device = {};
        instance = {};
    }

    bool initialize();
};

void transferBarrier(VkCommandBuffer commands, VkPipelineStageFlags stages, VkAccessFlags access) {
    VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = access;
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, stages, 0,
                         1, &barrier, 0, nullptr, 0, nullptr);
}

bool draw(const VulkanContext& context, std::span<Pixel> pixels,
          int width, int height, std::span<const RenderCommand> commands) {
    const auto device = context.device;
    FrameResources resources{device};

    VkBufferCreateInfo bufferInfo{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bufferInfo.size = pixels.size_bytes();
    bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if (!acquire(resources.buffer, [&](auto out) { return vkCreateBuffer(device, &bufferInfo, nullptr, out); })) return false;
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(device, resources.buffer, &requirements);
    VkPhysicalDeviceMemoryProperties properties{};
    vkGetPhysicalDeviceMemoryProperties(context.physical, &properties);
    constexpr auto flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    std::uint32_t type = 0;
    for (; type < properties.memoryTypeCount; ++type) {
        if ((requirements.memoryTypeBits & (1u << type)) &&
            (properties.memoryTypes[type].propertyFlags & flags) == flags) break;
    }
    if (type == properties.memoryTypeCount) return false;
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = type;
    if (!acquire(resources.memory, [&](auto out) { return vkAllocateMemory(device, &allocation, nullptr, out); }) ||
        vkBindBufferMemory(device, resources.buffer, resources.memory, 0) != VK_SUCCESS ||
        !acquire(resources.mapped, [&](auto out) { return vkMapMemory(device, resources.memory, 0, VK_WHOLE_SIZE, 0, out); })) {
        return false;
    }
    std::memcpy(resources.mapped, pixels.data(), pixels.size_bytes());

    VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    poolInfo.queueFamilyIndex = context.family;
    if (!acquire(resources.pool, [&](auto out) { return vkCreateCommandPool(device, &poolInfo, nullptr, out); })) return false;
    VkCommandBufferAllocateInfo commandInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    commandInfo.commandPool = resources.pool;
    commandInfo.commandBufferCount = 1;
    VkCommandBuffer recorded{};
    if (vkAllocateCommandBuffers(device, &commandInfo, &recorded) != VK_SUCCESS) return false;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(recorded, &begin) != VK_SUCCESS) return false;

    const auto fill = [&](VkDeviceSize first, VkDeviceSize count, Pixel color) {
        vkCmdFillBuffer(recorded, resources.buffer, first * sizeof(Pixel), count * sizeof(Pixel), color);
    };
    for (const auto& command : commands) {
        if (const auto* clear = std::get_if<ClearFrame>(&command)) {
            fill(0, pixels.size(), clear->color);
        } else {
            const auto& rectangle = std::get<FillRectangle>(command);
            const auto left = std::clamp(rectangle.left, 0, width);
            const auto right = std::clamp(rectangle.right, 0, width);
            if (left >= right) continue;
            const auto bottom = std::min(rectangle.bottom, height);
            for (int row = std::max(rectangle.top, 0); row < bottom; ++row) {
                fill(static_cast<VkDeviceSize>(row) * width + left, right - left, rectangle.color);
            }
        }
        transferBarrier(recorded, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
    }
    transferBarrier(recorded, VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
    if (vkEndCommandBuffer(recorded) != VK_SUCCESS) return false;

    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &recorded;
    VkQueue queue{};
    vkGetDeviceQueue(device, context.family, 0, &queue);
    if (vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE) != VK_SUCCESS) return false;
    // An out-of-memory result does not establish that submitted work has ended.
    VkResult idle = vkQueueWaitIdle(queue);
    while (idle == VK_ERROR_OUT_OF_HOST_MEMORY || idle == VK_ERROR_OUT_OF_DEVICE_MEMORY) {
        idle = vkQueueWaitIdle(queue);
    }
    if (idle != VK_SUCCESS) return false;
    std::memcpy(pixels.data(), resources.mapped, pixels.size_bytes());
    return true;
}

bool VulkanContext::initialize() {
    const VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    if (!acquire(instance, [&](auto out) { return vkCreateInstance(&info, nullptr, out); })) return false;

    std::uint32_t count = 0;
    if (vkEnumeratePhysicalDevices(instance, &count, nullptr) != VK_SUCCESS || !count) return false;
    std::vector<VkPhysicalDevice> devices(count);
    if (vkEnumeratePhysicalDevices(instance, &count, devices.data()) != VK_SUCCESS) return false;
    devices.resize(count);
    for (auto candidate : devices) {
        std::uint32_t familyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, nullptr);
        std::vector<VkQueueFamilyProperties> families(familyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, families.data());
        for (std::uint32_t index = 0; index < familyCount; ++index) {
            if (!(families[index].queueFlags & VK_QUEUE_GRAPHICS_BIT)) continue;
            const float priority = 1.0f;
            VkDeviceQueueCreateInfo queueInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
            queueInfo.queueFamilyIndex = index;
            queueInfo.queueCount = 1;
            queueInfo.pQueuePriorities = &priority;
            VkDeviceCreateInfo deviceInfo{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
            deviceInfo.queueCreateInfoCount = 1;
            deviceInfo.pQueueCreateInfos = &queueInfo;
            if (acquire(device, [&](auto out) { return vkCreateDevice(candidate, &deviceInfo, nullptr, out); })) {
                physical = candidate;
                family = index;
                return true;
            }
        }
    }
    return false;
}

}

bool renderVulkan(std::span<Pixel> pixels, int width, int height,
                  std::span<const RenderCommand> commands) {
    if (width <= 0 || height <= 0) return false;
    const auto stride = static_cast<std::size_t>(width);
    if (pixels.size() / stride != static_cast<std::size_t>(height) ||
        pixels.size() % stride != 0) return false;

    // Each render thread owns its context and queue.
    thread_local VulkanContext context;
    if ((context.device || context.initialize()) && draw(context, pixels, width, height, commands)) {
        return true;
    }
    context.reset();
    return false;
}

}
