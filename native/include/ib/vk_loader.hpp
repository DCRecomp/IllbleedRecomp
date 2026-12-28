// SPDX-License-Identifier: MIT
#pragma once
// Vulkan without the Vulkan SDK (IB14): the Khronos headers live in
// third_party/vulkan and the functions come from the system's vulkan-1.dll,
// loaded when first needed. The function pointers carry the Vulkan names, so
// the renderer code calls them as usual. Machines without a Vulkan driver get
// false from loadVulkan() and the game uses the software renderer and GDI.
#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>

#define IB_VK_FUNCTIONS(X)                                                                                           \
    X(vkCreateInstance) X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties)           \
    X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkGetPhysicalDeviceFeatures) X(vkGetPhysicalDeviceMemoryProperties) X(vkCreateDevice)              \
    X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkDeviceWaitIdle) X(vkCreateCommandPool) X(vkDestroyCommandPool)         \
    X(vkAllocateCommandBuffers) X(vkResetCommandBuffer) X(vkBeginCommandBuffer) X(vkEndCommandBuffer)                 \
    X(vkQueueSubmit) X(vkCreateFence) X(vkDestroyFence) X(vkResetFences) X(vkWaitForFences) X(vkCreateSemaphore)      \
    X(vkDestroySemaphore) X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) X(vkAllocateMemory)   \
    X(vkFreeMemory) X(vkInvalidateMappedMemoryRanges) X(vkBindBufferMemory) X(vkBindImageMemory) X(vkMapMemory) X(vkUnmapMemory) X(vkCreateImage)       \
    X(vkDestroyImage) X(vkGetImageMemoryRequirements) X(vkCreateImageView) X(vkDestroyImageView) X(vkCreateSampler)   \
    X(vkDestroySampler) X(vkCreateShaderModule) X(vkDestroyShaderModule) X(vkCreateDescriptorSetLayout)               \
    X(vkDestroyDescriptorSetLayout) X(vkCreatePipelineLayout) X(vkDestroyPipelineLayout) X(vkCreateGraphicsPipelines) \
    X(vkDestroyPipeline) X(vkCreateDescriptorPool) X(vkDestroyDescriptorPool) X(vkResetDescriptorPool)                \
    X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) X(vkCmdPipelineBarrier) X(vkCmdCopyBufferToImage)           \
    X(vkCmdCopyImageToBuffer) X(vkCmdBlitImage) X(vkCmdClearColorImage) X(vkCmdBeginRendering) X(vkCmdEndRendering)   \
    X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) X(vkCmdBindVertexBuffers) X(vkCmdPushConstants) X(vkCmdDraw)      \
    X(vkCmdSetViewport) X(vkCmdSetScissor) X(vkCmdSetDepthCompareOp) X(vkCmdSetDepthWriteEnable)                     \
    X(vkDestroySurfaceKHR) X(vkGetPhysicalDeviceSurfaceSupportKHR) X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR)       \
    X(vkGetPhysicalDeviceSurfaceFormatsKHR) X(vkGetPhysicalDeviceSurfacePresentModesKHR) X(vkCreateSwapchainKHR)      \
    X(vkDestroySwapchainKHR) X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) X(vkQueuePresentKHR)

#define IB_VK_DECLARE(name) extern PFN_##name name;
IB_VK_FUNCTIONS(IB_VK_DECLARE)
#undef IB_VK_DECLARE

// Windows surface creation; declared where VK_USE_PLATFORM_WIN32_KHR is set.
#ifdef VK_USE_PLATFORM_WIN32_KHR
extern PFN_vkCreateWin32SurfaceKHR vkCreateWin32SurfaceKHR;
#endif

namespace ib::native {
// Loads vulkan-1.dll and every function above once; false when the library or a
// function is missing (no Vulkan driver installed).
bool loadVulkan();
// After loadVulkan() said false: the library is there, but it is too old.
bool vulkanTooOld();
}
