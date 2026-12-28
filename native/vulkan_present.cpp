// SPDX-License-Identifier: MIT
#include "ib/vulkan_present.hpp"
#include "ib/picture_area.hpp"

#define NOMINMAX
#define VK_USE_PLATFORM_WIN32_KHR
#include <windows.h>
#include "ib/vk_loader.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <vector>

namespace ib::native {

struct VulkanPresenter::State {
    HWND window = nullptr;
    HINSTANCE module = nullptr;
    VkInstance instance = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t family = 0;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer commands = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    VkSemaphore acquired = VK_NULL_HANDLE, finished = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_B8G8R8A8_UNORM;
    VkExtent2D extent{};
    std::vector<VkImage> images;
    bool stale = true, vsync = false, smooth = true, stretch = false, ready = false, inFlight = false;
    std::string name;
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    uint64_t builds = 0;
    double waitSeconds = 0;
    std::string problem;

    bool fail(const char* step, int answer) {
        problem = std::string(step) + " (" + std::to_string(answer) + ")";
        return false;
    }
    // Runs a call that can wait for the card or for the monitor.
    template <class Call> VkResult waited(Call call) {
        const auto began = std::chrono::steady_clock::now();
        const VkResult r = call();
        waitSeconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
        return r;
    }
    // Upload path: a host-visible buffer and the frame image it is copied into.
    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    VkDeviceSize stagingSize = 0;
    VkImage frame = VK_NULL_HANDLE;
    VkDeviceMemory frameMemory = VK_NULL_HANDLE;
    uint32_t frameWidth = 0, frameHeight = 0;
    uint64_t frameContent = 0; // identity of the picture in `frame` (0: none)

    ~State() {
        if (device) {
            vkDeviceWaitIdle(device);
            freeFrame();
            if (staging) vkDestroyBuffer(device, staging, nullptr);
            if (stagingMemory) vkFreeMemory(device, stagingMemory, nullptr);
            if (swapchain) vkDestroySwapchainKHR(device, swapchain, nullptr);
            if (acquired) vkDestroySemaphore(device, acquired, nullptr);
            if (finished) vkDestroySemaphore(device, finished, nullptr);
            if (fence) vkDestroyFence(device, fence, nullptr);
            if (pool) vkDestroyCommandPool(device, pool, nullptr);
            vkDestroyDevice(device, nullptr);
        }
        if (surface) vkDestroySurfaceKHR(instance, surface, nullptr);
        if (instance) vkDestroyInstance(instance, nullptr);
    }

    bool memoryType(uint32_t bits, VkMemoryPropertyFlags flags, uint32_t& out) const {
        VkPhysicalDeviceMemoryProperties p;
        vkGetPhysicalDeviceMemoryProperties(physical, &p);
        for (uint32_t i = 0; i < p.memoryTypeCount; ++i)
            if ((bits & (1u << i)) && (p.memoryTypes[i].propertyFlags & flags) == flags) { out = i; return true; }
        return false;
    }

    bool init() {
        if (!loadVulkan()) return fail("driver", 0); // no Vulkan driver: the window uses GDI
        problem = "inicio"; // the steps below only differ for who has the card at hand
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName = "Illbleed Recompiled";
        app.apiVersion = VK_API_VERSION_1_1;
        const char* extensions[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
        VkInstanceCreateInfo ii{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ii.pApplicationInfo = &app;
        ii.enabledExtensionCount = 2;
        ii.ppEnabledExtensionNames = extensions;
        if (const auto r = vkCreateInstance(&ii, nullptr, &instance); r != VK_SUCCESS) return fail("instancia", r);
        VkWin32SurfaceCreateInfoKHR si{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
        si.hinstance = module;
        si.hwnd = window;
        if (const auto r = vkCreateWin32SurfaceKHR(instance, &si, nullptr, &surface); r != VK_SUCCESS) return fail("janela", r);
        uint32_t count = 0;
        vkEnumeratePhysicalDevices(instance, &count, nullptr);
        std::vector<VkPhysicalDevice> devices(count);
        vkEnumeratePhysicalDevices(instance, &count, devices.data());
        // A discrete GPU first, then any device that can present to the window.
        for (int pass = 0; pass < 2 && !physical; ++pass) {
            for (auto d : devices) {
                VkPhysicalDeviceProperties p;
                vkGetPhysicalDeviceProperties(d, &p);
                if (pass == 0 && p.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) continue;
                uint32_t qn = 0;
                vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, nullptr);
                std::vector<VkQueueFamilyProperties> qs(qn);
                vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, qs.data());
                for (uint32_t q = 0; q < qn; ++q) {
                    VkBool32 present = VK_FALSE;
                    vkGetPhysicalDeviceSurfaceSupportKHR(d, q, surface, &present);
                    if ((qs[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) {
                        physical = d;
                        family = q;
                        name = p.deviceName;
                        break;
                    }
                }
                if (physical) break;
            }
        }
        if (!physical) return fail("nenhuma placa mostra nesta janela", 0);
        const float priority = 1;
        VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        qi.queueFamilyIndex = family;
        qi.queueCount = 1;
        qi.pQueuePriorities = &priority;
        const char* deviceExtensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        di.queueCreateInfoCount = 1;
        di.pQueueCreateInfos = &qi;
        di.enabledExtensionCount = 1;
        di.ppEnabledExtensionNames = deviceExtensions;
        if (const auto r = vkCreateDevice(physical, &di, nullptr, &device); r != VK_SUCCESS) return fail("placa", r);
        vkGetDeviceQueue(device, family, 0, &queue);
        VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pi.queueFamilyIndex = family;
        if (vkCreateCommandPool(device, &pi, nullptr, &pool) != VK_SUCCESS) return false;
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = pool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(device, &ai, &commands) != VK_SUCCESS) return false;
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        return vkCreateFence(device, &fi, nullptr, &fence) == VK_SUCCESS &&
               vkCreateSemaphore(device, &sci, nullptr, &acquired) == VK_SUCCESS &&
               vkCreateSemaphore(device, &sci, nullptr, &finished) == VK_SUCCESS;
    }

    void waitFrame() {
        if (!inFlight) return;
        waited([&] { return vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX); });
        inFlight = false;
    }

    // (Re)creates the swapchain at the window's size. False while minimised.
    bool rebuild() {
        waitFrame();
        vkDeviceWaitIdle(device);
        VkSurfaceCapabilitiesKHR caps;
        if (const auto r = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical, surface, &caps); r != VK_SUCCESS) return fail("superficie", r);
        RECT area{};
        GetClientRect(window, &area);
        VkExtent2D size = caps.currentExtent;
        if (size.width == 0xffffffffu) size = {uint32_t(area.right), uint32_t(area.bottom)};
        size.width = std::clamp(size.width, caps.minImageExtent.width, caps.maxImageExtent.width);
        size.height = std::clamp(size.height, caps.minImageExtent.height, caps.maxImageExtent.height);
        if (!size.width || !size.height) return false;
        uint32_t n = 0;
        vkGetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &n, nullptr);
        std::vector<VkSurfaceFormatKHR> formats(n);
        vkGetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &n, formats.data());
        VkSurfaceFormatKHR chosen = formats.empty() ? VkSurfaceFormatKHR{VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR}
                                                    : formats[0];
        for (const auto& f : formats)
            if (f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) { chosen = f; break; }
        vkGetPhysicalDeviceSurfacePresentModesKHR(physical, surface, &n, nullptr);
        std::vector<VkPresentModeKHR> modes(n);
        vkGetPhysicalDeviceSurfacePresentModesKHR(physical, surface, &n, modes.data());
        mode = VK_PRESENT_MODE_FIFO_KHR;
        if (!vsync) {
            for (auto m : modes) if (m == VK_PRESENT_MODE_IMMEDIATE_KHR) mode = m;
            for (auto m : modes) if (m == VK_PRESENT_MODE_MAILBOX_KHR) mode = m;
        }
        VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        ci.surface = surface;
        ci.minImageCount = std::max(caps.minImageCount, 3u);
        if (caps.maxImageCount) ci.minImageCount = std::min(ci.minImageCount, caps.maxImageCount);
        ci.imageFormat = chosen.format;
        ci.imageColorSpace = chosen.colorSpace;
        ci.imageExtent = size;
        ci.imageArrayLayers = 1;
        ci.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        ci.preTransform = caps.currentTransform;
        ci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        ci.presentMode = mode;
        ci.clipped = VK_TRUE;
        ci.oldSwapchain = swapchain;
        VkSwapchainKHR created = VK_NULL_HANDLE;
        const VkResult r = vkCreateSwapchainKHR(device, &ci, nullptr, &created);
        if (swapchain) vkDestroySwapchainKHR(device, swapchain, nullptr);
        swapchain = VK_NULL_HANDLE;
        if (r != VK_SUCCESS) return fail("imagens da janela", r);
        ++builds;
        swapchain = created;
        format = chosen.format;
        extent = size;
        vkGetSwapchainImagesKHR(device, swapchain, &n, nullptr);
        images.resize(n);
        vkGetSwapchainImagesKHR(device, swapchain, &n, images.data());
        stale = false;
        return true;
    }

    void freeFrame() {
        if (frame) vkDestroyImage(device, frame, nullptr);
        if (frameMemory) vkFreeMemory(device, frameMemory, nullptr);
        frame = VK_NULL_HANDLE;
        frameMemory = VK_NULL_HANDLE;
        frameWidth = frameHeight = 0;
        frameContent = 0;
    }

    bool ensureUpload(uint32_t w, uint32_t h) {
        const VkDeviceSize bytes = VkDeviceSize(w) * h * 4;
        if (stagingSize < bytes) {
            waitFrame();
            if (staging) vkDestroyBuffer(device, staging, nullptr);
            if (stagingMemory) vkFreeMemory(device, stagingMemory, nullptr);
            staging = VK_NULL_HANDLE;
            stagingMemory = VK_NULL_HANDLE;
            stagingSize = 0;
            VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            bi.size = bytes;
            bi.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
            if (vkCreateBuffer(device, &bi, nullptr, &staging) != VK_SUCCESS) return false;
            VkMemoryRequirements req;
            vkGetBufferMemoryRequirements(device, staging, &req);
            VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            ma.allocationSize = req.size;
            if (!memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                            ma.memoryTypeIndex) ||
                vkAllocateMemory(device, &ma, nullptr, &stagingMemory) != VK_SUCCESS ||
                vkBindBufferMemory(device, staging, stagingMemory, 0) != VK_SUCCESS)
                return false;
            stagingSize = bytes;
        }
        if (frame && frameWidth == w && frameHeight == h) return true;
        waitFrame();
        freeFrame();
        VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ii.imageType = VK_IMAGE_TYPE_2D;
        ii.format = VK_FORMAT_R8G8B8A8_UNORM;
        ii.extent = {w, h, 1};
        ii.mipLevels = 1;
        ii.arrayLayers = 1;
        ii.samples = VK_SAMPLE_COUNT_1_BIT;
        ii.tiling = VK_IMAGE_TILING_OPTIMAL;
        ii.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if (vkCreateImage(device, &ii, nullptr, &frame) != VK_SUCCESS) return false;
        VkMemoryRequirements req;
        vkGetImageMemoryRequirements(device, frame, &req);
        VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ma.allocationSize = req.size;
        if (!memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, ma.memoryTypeIndex) ||
            vkAllocateMemory(device, &ma, nullptr, &frameMemory) != VK_SUCCESS ||
            vkBindImageMemory(device, frame, frameMemory, 0) != VK_SUCCESS)
            return false;
        frameWidth = w;
        frameHeight = h;
        return true;
    }
};

namespace {
void transition(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags srcAccess,
                VkAccessFlags dstAccess, VkPipelineStageFlags srcStage, VkPipelineStageFlags dstStage) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.oldLayout = from;
    b.newLayout = to;
    b.srcAccessMask = srcAccess;
    b.dstAccessMask = dstAccess;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &b);
}
}

VulkanPresenter::VulkanPresenter(void* window, void* instance) : s_(std::make_unique<State>()) {
    s_->window = static_cast<HWND>(window);
    s_->module = static_cast<HINSTANCE>(instance);
    s_->ready = s_->init();
}

VulkanPresenter::~VulkanPresenter() = default;

bool VulkanPresenter::available() const { return s_->ready; }
std::string VulkanPresenter::device() const { return s_->name; }
void VulkanPresenter::resized() { s_->stale = true; }
void VulkanPresenter::setVsync(bool on) {
    if (s_->vsync != on) { s_->vsync = on; s_->stale = true; }
}
void VulkanPresenter::setSmooth(bool on) { s_->smooth = on; }
void VulkanPresenter::setStretch(bool on) { s_->stretch = on; }
uint64_t VulkanPresenter::rebuilds() const { return s_->builds > 1 ? s_->builds - 1 : 0; }
double VulkanPresenter::waitSeconds() const { return s_->waitSeconds; }
std::string VulkanPresenter::problem() const { return s_->problem; }
std::string VulkanPresenter::mode() const {
    if (!s_->builds) return "none";
    const char* name = s_->mode == VK_PRESENT_MODE_MAILBOX_KHR ? "mailbox" : s_->mode == VK_PRESENT_MODE_IMMEDIATE_KHR ? "immediate" : "fifo";
    return name + (" " + std::to_string(s_->extent.width)) + "x" + std::to_string(s_->extent.height);
}

bool VulkanPresenter::present(const uint32_t* rgba, uint32_t width, uint32_t height, uint64_t content, bool wide) {
    State& s = *s_;
    if (!s.ready) return false;
    if (IsIconic(s.window)) return true;
    if (s.stale && !s.rebuild()) return true; // minimised or not ready yet: nothing to show
    const bool blank = !rgba || !width || !height;
    if (blank) width = height = 1;
    if (blank) content = 0;
    if (!s.ensureUpload(width, height)) return s.fail("memoria para o quadro", 0);
    s.waitFrame();
    // The same picture as last time stays in `frame`: no copy, no upload.
    const bool reuse = content != 0 && content == s.frameContent;
    if (!reuse) {
        void* map = nullptr;
        vkMapMemory(s.device, s.stagingMemory, 0, VK_WHOLE_SIZE, 0, &map);
        if (blank) std::memset(map, 0, 4);
        else std::memcpy(map, rgba, size_t(width) * height * 4);
        vkUnmapMemory(s.device, s.stagingMemory);
    }

    uint32_t index = 0;
    VkResult r = s.waited([&] { return vkAcquireNextImageKHR(s.device, s.swapchain, UINT64_MAX, s.acquired, VK_NULL_HANDLE, &index); });
    if (r == VK_ERROR_OUT_OF_DATE_KHR) { s.stale = true; return true; }
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) return s.fail("imagem livre", r);
    const VkImage target = s.images[index];

    VkCommandBuffer cmd = s.commands;
    vkResetCommandBuffer(cmd, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);
    if (!reuse) {
        transition(cmd, s.frame, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                   VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {width, height, 1};
        vkCmdCopyBufferToImage(cmd, s.staging, s.frame, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        transition(cmd, s.frame, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                   VK_PIPELINE_STAGE_TRANSFER_BIT);
    }
    transition(cmd, target, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
               VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    const VkClearColorValue black{{0, 0, 0, 1}};
    const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdClearColorImage(cmd, target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
    if (!blank) {
        const PictureArea area = pictureArea(int(s.extent.width), int(s.extent.height), s.stretch, wide);
        // The clear finishes before the blit writes over it.
        transition(cmd, target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                   VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.srcOffsets[1] = {int32_t(width), int32_t(height), 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.dstOffsets[0] = {area.x, area.y, 0};
        blit.dstOffsets[1] = {area.x + area.width, area.y + area.height, 1};
        vkCmdBlitImage(cmd, s.frame, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
                       s.smooth ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
    }
    transition(cmd, target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_TRANSFER_WRITE_BIT, 0,
               VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    if (vkEndCommandBuffer(cmd) != VK_SUCCESS) return false;
    const VkPipelineStageFlags wait = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.waitSemaphoreCount = 1;
    si.pWaitSemaphores = &s.acquired;
    si.pWaitDstStageMask = &wait;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    si.signalSemaphoreCount = 1;
    si.pSignalSemaphores = &s.finished;
    vkResetFences(s.device, 1, &s.fence);
    r = vkQueueSubmit(s.queue, 1, &si, s.fence);
    if (r != VK_SUCCESS) {
        s.frameContent = 0;
        return s.fail("envio", r);
    }
    s.inFlight = true;
    s.frameContent = content; // `frame` now holds this picture (TRANSFER_SRC layout)
    VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = &s.finished;
    pi.swapchainCount = 1;
    pi.pSwapchains = &s.swapchain;
    pi.pImageIndices = &index;
    r = s.waited([&] { return vkQueuePresentKHR(s.queue, &pi); });
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) s.stale = true;
    else if (r != VK_SUCCESS) return s.fail("exibicao", r);
    return true;
}

} // namespace ib::native
