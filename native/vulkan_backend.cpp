// SPDX-License-Identifier: MIT
#include "ib/vulkan_backend.hpp"

#include "contact_blend_frag_spv.h"
#include "contact_blend_samples_frag_spv.h"
#include "contact_depth_frag_spv.h"
#include "contact_depth_samples_frag_spv.h"
#include "contact_frag_spv.h"
#include "pvr_frag_spv.h"
#include "pvr_samples_frag_spv.h"
#include "pvr_vert_spv.h"
#include "screen_vert_spv.h"

#include "ib/vk_loader.hpp"

#include <algorithm>
#include <chrono>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <unordered_map>

namespace ib::native::render {
namespace {
constexpr VkFormat kColor = VK_FORMAT_R8G8B8A8_UNORM, kDepth = VK_FORMAT_D32_SFLOAT, kTexel = VK_FORMAT_B8G8R8A8_UNORM,
                   kNear = VK_FORMAT_R32_SFLOAT, kShade = VK_FORMAT_R16G16_SFLOAT;

struct PackedVertex { float x, y, z, u, v; uint32_t base, offset; };
struct PushConstants { float width, height; uint32_t flags; float alphaRef; };
// The contact shadow (contact_depth.frag, contact.frag, contact_blend.frag). Focal: distance from the eye to the
// picture in pixels of the console's picture, estimated from the game's drawings. Radius: how far the shadow reaches,
// in game units.
// Spacing: with a larger picture the shadow has one point for each 2x2 pixels, as it is soft and costs the most.
struct ContactConstants { float width, height, focal, radius, strength, fog; int32_t spacing; };
constexpr float kFocal = 405, kContactRadius = 1.2f, kContactStrength = 1;
constexpr uint32_t contactSpacing(unsigned scale) { return scale > 1 ? 2 : 1; }
constexpr uint32_t kPushBytes = std::max(sizeof(PushConstants), sizeof(ContactConstants));
struct FrameUniforms {
    float fogColorTable[4], fogColorVertex[4];
    float fogDensity, pad[3];
    uint32_t fogTable[128];
};

struct Buffer { VkBuffer buffer = VK_NULL_HANDLE; VkDeviceMemory memory = VK_NULL_HANDLE; VkDeviceSize size = 0; bool coherent = true; };
struct Image { VkImage image = VK_NULL_HANDLE; VkDeviceMemory memory = VK_NULL_HANDLE; VkImageView view = VK_NULL_HANDLE; };

VkBlendFactor factor(uint8_t f, bool source) {
    switch (f) {
    case 0: return VK_BLEND_FACTOR_ZERO;
    case 1: return VK_BLEND_FACTOR_ONE;
    case 2: return source ? VK_BLEND_FACTOR_DST_COLOR : VK_BLEND_FACTOR_SRC_COLOR;
    case 3: return source ? VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR : VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case 4: return VK_BLEND_FACTOR_SRC_ALPHA;
    case 5: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case 6: return VK_BLEND_FACTOR_DST_ALPHA;
    default: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    }
}
VkSamplerAddressMode address(bool clamp, bool flip) {
    return clamp ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : flip ? VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT
                                                                : VK_SAMPLER_ADDRESS_MODE_REPEAT;
}
}

struct VulkanBackend::State {
    bool tried = false, ready = false;
    VulkanProblem problem = VulkanProblem::None;
    double cardSeconds = 0, copySeconds = 0;
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t family = 0;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer commands = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkShaderModule vertex = VK_NULL_HANDLE, fragment = VK_NULL_HANDLE, fragmentSamples = VK_NULL_HANDLE;
    VkShaderModule screen = VK_NULL_HANDLE, contact = VK_NULL_HANDLE;
    VkShaderModule contactDepth = VK_NULL_HANDLE, contactDepthSamples = VK_NULL_HANDLE; // these two read the depth of the drawing
    VkShaderModule contactBlend = VK_NULL_HANDLE, contactBlendSamples = VK_NULL_HANDLE;
    unsigned maxSamples = 1, maxAnisotropy = 1;
    std::map<int, VkPipeline> pipelines;
    std::array<VkSampler, 18> samplers{};
    std::array<VkSampler, 9> clearSamplers{}; // anisotropic, for the quality below
    unsigned clearAnisotropy = 1, clearSamples = 1;
    Image color, depth;    // one sample per pixel; depth has the samples of the drawing
    Image colorSamples;    // with smoothing: the drawing, averaged into color at the end
    Image nearMap, shade;  // contact shadow: the small copy of the depth, and the light before it is averaged
    unsigned targetSamples = 1;
    bool targetContact = false;
    uint32_t width = 0, height = 0;
    Buffer readback, readbackHigh;
    Image reduced;
    unsigned targetScale = 1;
    std::string name;
    // Kept across frames (IB14 performance): textures by content key, the
    // white texture of untextured draws, buffers that only grow and one
    // descriptor pool reset per frame.
    struct CachedImage { Image image; uint64_t lastUse = 0, queued = 0, bytes = 0; bool uploaded = false; };
    std::unordered_map<uint64_t, CachedImage> textures;
    uint64_t textureBytes = 0;
    static constexpr uint64_t kTextureBudget = 1024ull << 20; // the ones of the current picture always stay
    // Releases the textures unused for more than `pictures`. Only with the GPU idle.
    void releaseTextures(uint64_t pictures) {
        for (auto it = textures.begin(); it != textures.end();) {
            if (frame - it->second.lastUse <= pictures) { ++it; continue; }
            destroy(it->second.image);
            textureBytes -= it->second.bytes;
            it = textures.erase(it);
        }
    }
    Image white;
    bool whiteUploaded = false;
    Buffer vertices, uniforms, staging;
    VkDescriptorPool descriptorPool = VK_NULL_HANDLE;
    uint32_t poolSets = 0;
    uint64_t frame = 0, uploads = 0;
    std::atomic<uint64_t> simplified{0};

    bool ensureBuffer(Buffer& b, VkDeviceSize size, VkBufferUsageFlags usage) {
        if (b.buffer && b.size >= size) return true;
        destroy(b);
        return makeBuffer(b, std::max<VkDeviceSize>(size + size / 2, 64 * 1024), usage);
    }

    ~State() {
        if (!device) { if (instance) vkDestroyInstance(instance, nullptr); return; }
        vkDeviceWaitIdle(device);
        freeTarget();
        destroy(readback);
        destroy(readbackHigh);
        destroy(reduced);
        for (auto& [k, t] : textures) destroy(t.image);
        destroy(white);
        destroy(vertices); destroy(uniforms); destroy(staging);
        if (descriptorPool) vkDestroyDescriptorPool(device, descriptorPool, nullptr);
        for (auto& [k, p] : pipelines) vkDestroyPipeline(device, p, nullptr);
        for (auto smp : samplers) if (smp) vkDestroySampler(device, smp, nullptr);
        for (auto smp : clearSamplers) if (smp) vkDestroySampler(device, smp, nullptr);
        for (auto m : {vertex, fragment, fragmentSamples, screen, contact, contactDepth, contactDepthSamples, contactBlend, contactBlendSamples})
            if (m) vkDestroyShaderModule(device, m, nullptr);
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (setLayout) vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
        if (fence) vkDestroyFence(device, fence, nullptr);
        if (pool) vkDestroyCommandPool(device, pool, nullptr);
        vkDestroyDevice(device, nullptr);
        vkDestroyInstance(instance, nullptr);
    }

    bool memoryType(uint32_t bits, VkMemoryPropertyFlags flags, uint32_t& out) const {
        VkPhysicalDeviceMemoryProperties p;
        vkGetPhysicalDeviceMemoryProperties(physical, &p);
        for (uint32_t i = 0; i < p.memoryTypeCount; ++i)
            if ((bits & (1u << i)) && (p.memoryTypes[i].propertyFlags & flags) == flags) { out = i; return true; }
        return false;
    }
    // Readback buffers use cached host memory: reading uncached (write-combined)
    // memory with the CPU is many times slower.
    bool makeBuffer(Buffer& b, VkDeviceSize size, VkBufferUsageFlags usage, bool readback = false) {
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = size;
        info.usage = usage;
        if (vkCreateBuffer(device, &info, nullptr, &b.buffer) != VK_SUCCESS) return false;
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(device, b.buffer, &req);
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = req.size;
        constexpr VkMemoryPropertyFlags visible = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, cached = VK_MEMORY_PROPERTY_HOST_CACHED_BIT,
                                        coherent = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        bool found = false;
        b.coherent = true;
        if (readback) {
            found = memoryType(req.memoryTypeBits, visible | cached | coherent, alloc.memoryTypeIndex);
            if (!found && memoryType(req.memoryTypeBits, visible | cached, alloc.memoryTypeIndex)) found = true, b.coherent = false;
        }
        if (!found && !memoryType(req.memoryTypeBits, visible | coherent, alloc.memoryTypeIndex)) return false;
        if (vkAllocateMemory(device, &alloc, nullptr, &b.memory) != VK_SUCCESS) return false;
        b.size = size;
        return vkBindBufferMemory(device, b.buffer, b.memory, 0) == VK_SUCCESS;
    }
    void destroy(Buffer& b) {
        if (b.buffer) vkDestroyBuffer(device, b.buffer, nullptr);
        if (b.memory) vkFreeMemory(device, b.memory, nullptr);
        b = {};
    }
    bool makeImage(Image& img, uint32_t w, uint32_t h, uint32_t levels, VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspect,
                   unsigned samples = 1) {
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = format;
        info.extent = {w, h, 1};
        info.mipLevels = levels;
        info.arrayLayers = 1;
        info.samples = VkSampleCountFlagBits(samples);
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = usage;
        info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vkCreateImage(device, &info, nullptr, &img.image) != VK_SUCCESS) return false;
        VkMemoryRequirements req;
        vkGetImageMemoryRequirements(device, img.image, &req);
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = req.size;
        if (!memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, alloc.memoryTypeIndex) ||
            vkAllocateMemory(device, &alloc, nullptr, &img.memory) != VK_SUCCESS ||
            vkBindImageMemory(device, img.image, img.memory, 0) != VK_SUCCESS)
            return false;
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = img.image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = format;
        view.subresourceRange = {aspect, 0, levels, 0, 1};
        return vkCreateImageView(device, &view, nullptr, &img.view) == VK_SUCCESS;
    }
    void destroy(Image& img) {
        if (img.view) vkDestroyImageView(device, img.view, nullptr);
        if (img.image) vkDestroyImage(device, img.image, nullptr);
        if (img.memory) vkFreeMemory(device, img.memory, nullptr);
        img = {};
    }
    void freeTarget() { destroy(color); destroy(depth); destroy(colorSamples); destroy(nearMap); destroy(shade); }

    bool init() {
        tried = true;
        // Without a Vulkan driver the software renderer stays; the log and the screen say why.
        const auto fail = [this](VulkanProblem why) { problem = why; return false; };
        if (!loadVulkan()) return fail(vulkanTooOld() ? VulkanProblem::OldDriver : VulkanProblem::NoDriver);
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName = "Illbleed Recompiled";
        app.apiVersion = VK_API_VERSION_1_3;
        VkInstanceCreateInfo ii{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ii.pApplicationInfo = &app;
        if (vkCreateInstance(&ii, nullptr, &instance) != VK_SUCCESS) return fail(VulkanProblem::NoInstance);
        uint32_t count = 0;
        vkEnumeratePhysicalDevices(instance, &count, nullptr);
        std::vector<VkPhysicalDevice> devices(count);
        vkEnumeratePhysicalDevices(instance, &count, devices.data());
        for (int pass = 0; pass < 2 && !physical; ++pass) {
            for (auto d : devices) {
                VkPhysicalDeviceProperties p;
                vkGetPhysicalDeviceProperties(d, &p);
                if (p.apiVersion < VK_API_VERSION_1_3) continue;
                if (pass == 0 && p.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) continue;
                uint32_t qn = 0;
                vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, nullptr);
                std::vector<VkQueueFamilyProperties> qs(qn);
                vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, qs.data());
                for (uint32_t q = 0; q < qn; ++q)
                    if (qs[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) { physical = d; family = q; name = p.deviceName; break; }
                if (physical) break;
            }
        }
        if (!physical) return fail(VulkanProblem::NoCard);
        const float priority = 1;
        VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        qi.queueFamilyIndex = family;
        qi.queueCount = 1;
        qi.pQueuePriorities = &priority;
        VkPhysicalDeviceVulkan13Features v13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        v13.dynamicRendering = VK_TRUE;
        // Enhancements (IB17.4): only what the card has.
        VkPhysicalDeviceFeatures has{}, use{};
        vkGetPhysicalDeviceFeatures(physical, &has);
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(physical, &props);
        if (has.sampleRateShading) {
            const VkSampleCountFlags counts = props.limits.framebufferColorSampleCounts & props.limits.framebufferDepthSampleCounts &
                                              props.limits.sampledImageDepthSampleCounts;
            for (unsigned n = 2; n <= 8; n *= 2) if (counts & n) maxSamples = n;
        }
        if (has.samplerAnisotropy) maxAnisotropy = unsigned(std::clamp(props.limits.maxSamplerAnisotropy, 1.f, 16.f));
        use.sampleRateShading = maxSamples > 1;
        use.samplerAnisotropy = maxAnisotropy > 1;
        VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        di.pNext = &v13;
        di.pEnabledFeatures = &use;
        di.queueCreateInfoCount = 1;
        di.pQueueCreateInfos = &qi;
        if (vkCreateDevice(physical, &di, nullptr, &device) != VK_SUCCESS) return fail(VulkanProblem::NoDevice);
        vkGetDeviceQueue(device, family, 0, &queue);
        VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pi.queueFamilyIndex = family;
        if (vkCreateCommandPool(device, &pi, nullptr, &pool) != VK_SUCCESS) return fail(VulkanProblem::NoResources);
        VkCommandBufferAllocateInfo ci{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ci.commandPool = pool;
        ci.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ci.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(device, &ci, &commands) != VK_SUCCESS) return fail(VulkanProblem::NoResources);
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        if (vkCreateFence(device, &fi, nullptr, &fence) != VK_SUCCESS) return fail(VulkanProblem::NoResources);
        VkDescriptorSetLayoutBinding bindings[3]{};
        bindings[0] = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        bindings[1] = {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        bindings[2] = {2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}; // contact_blend.frag only
        VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dl.bindingCount = 3;
        dl.pBindings = bindings;
        if (vkCreateDescriptorSetLayout(device, &dl, nullptr, &setLayout) != VK_SUCCESS) return fail(VulkanProblem::NoResources);
        VkPushConstantRange push{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, kPushBytes};
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pl.setLayoutCount = 1;
        pl.pSetLayouts = &setLayout;
        pl.pushConstantRangeCount = 1;
        pl.pPushConstantRanges = &push;
        if (vkCreatePipelineLayout(device, &pl, nullptr, &layout) != VK_SUCCESS) return fail(VulkanProblem::NoResources);
        auto module = [&](const uint32_t* code, size_t bytes, VkShaderModule& out) {
            VkShaderModuleCreateInfo si{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            si.codeSize = bytes;
            si.pCode = code;
            return vkCreateShaderModule(device, &si, nullptr, &out) == VK_SUCCESS;
        };
        if (!module(kPvrVert, sizeof(kPvrVert), vertex) || !module(kPvrFrag, sizeof(kPvrFrag), fragment) ||
            !module(kScreenVert, sizeof(kScreenVert), screen) || !module(kContactFrag, sizeof(kContactFrag), contact) ||
            !module(kContactDepthFrag, sizeof(kContactDepthFrag), contactDepth) ||
            !module(kContactBlendFrag, sizeof(kContactBlendFrag), contactBlend))
            return fail(VulkanProblem::NoResources);
        if (maxSamples > 1 && (!module(kPvrSamplesFrag, sizeof(kPvrSamplesFrag), fragmentSamples) ||
                               !module(kContactDepthSamplesFrag, sizeof(kContactDepthSamplesFrag), contactDepthSamples) ||
                               !module(kContactBlendSamplesFrag, sizeof(kContactBlendSamplesFrag), contactBlendSamples)))
            maxSamples = 1;
        for (int filter = 0; filter < 2; ++filter)
            for (int wrap = 0; wrap < 9; ++wrap)
                // same bias as the software model and the reference sampler
                if (!makeSampler(samplers[size_t(filter * 9 + wrap)], filter, wrap, -1.5f, 1)) return fail(VulkanProblem::NoResources);
        return true;
    }

    bool makeSampler(VkSampler& out, bool linear, int wrap, float bias, unsigned anisotropy) {
        VkSamplerCreateInfo s{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        s.magFilter = s.minFilter = linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
        s.mipmapMode = linear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
        const VkSamplerAddressMode modes[3] = {VK_SAMPLER_ADDRESS_MODE_REPEAT, VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT,
                                               VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
        s.addressModeU = modes[wrap / 3];
        s.addressModeV = modes[wrap % 3];
        s.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        s.mipLodBias = bias;
        s.anisotropyEnable = anisotropy > 1;
        s.maxAnisotropy = float(anisotropy);
        s.maxLod = VK_LOD_CLAMP_NONE;
        return vkCreateSampler(device, &s, nullptr, &out) == VK_SUCCESS;
    }
    // The console's sampler takes textures sharper than the picture can show, which flickers in motion. The
    // anisotropic one takes the size that the picture shows, or the size that the samples of a pixel show.
    bool clearTextures(unsigned anisotropy, unsigned samples) {
        if (clearSamplers[0] && anisotropy == clearAnisotropy && samples == clearSamples) return true;
        for (auto& smp : clearSamplers) { if (smp) vkDestroySampler(device, smp, nullptr); smp = VK_NULL_HANDLE; }
        clearAnisotropy = anisotropy;
        clearSamples = samples;
        for (int wrap = 0; wrap < 9; ++wrap)
            if (!makeSampler(clearSamplers[size_t(wrap)], true, wrap, -0.5f * std::log2(float(samples)), anisotropy)) {
                for (auto& smp : clearSamplers) { if (smp) vkDestroySampler(device, smp, nullptr); smp = VK_NULL_HANDLE; }
                return false;
            }
        return true;
    }

    // The drawings of the game, and the three steps of the contact shadow over the whole picture.
    enum class Step { Draw, ContactDepth, Contact, ContactBlend };
    VkPipeline pipeline(bool blend, uint8_t src, uint8_t dst, unsigned samples) {
        return pipeline(Step::Draw, blend, src, dst, samples);
    }
    VkPipeline pipeline(Step step, bool blend, uint8_t src, uint8_t dst, unsigned samples) {
        const int key = (int(step) * 16 + int(samples)) * 128 + (blend ? 1 + src * 8 + dst : 0);
        if (auto it = pipelines.find(key); it != pipelines.end()) return it->second;
        const bool draws = step == Step::Draw, onPicture = draws || step == Step::ContactBlend, many = samples > 1;
        const VkShaderModule painter = draws ? (many ? fragmentSamples : fragment)
                                       : step == Step::ContactDepth ? (many ? contactDepthSamples : contactDepth)
                                       : step == Step::ContactBlend ? (many ? contactBlendSamples : contactBlend) : contact;
        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT,
                     draws ? vertex : screen, "main", nullptr};
        stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT,
                     painter, "main", nullptr};
        VkVertexInputBindingDescription binding{0, sizeof(PackedVertex), VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription attrs[5] = {
            {0, 0, VK_FORMAT_R32G32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32_SFLOAT, 8}, {2, 0, VK_FORMAT_R32G32_SFLOAT, 12},
            {3, 0, VK_FORMAT_B8G8R8A8_UNORM, 20}, {4, 0, VK_FORMAT_B8G8R8A8_UNORM, 24}};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = draws ? 1 : 0;
        vi.pVertexBindingDescriptions = &binding;
        vi.vertexAttributeDescriptionCount = draws ? 5 : 0;
        vi.pVertexAttributeDescriptions = attrs;
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE; // culling is resolved in the command list
        rs.lineWidth = 1;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        // The first steps of the shadow write one value per point, whatever the samples of the picture.
        ms.rasterizationSamples = onPicture ? VkSampleCountFlagBits(samples) : VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = draws;
        VkPipelineColorBlendAttachmentState att{};
        att.colorWriteMask = 0xf;
        if (blend) {
            att.blendEnable = VK_TRUE;
            att.srcColorBlendFactor = att.srcAlphaBlendFactor = factor(src, true);
            att.dstColorBlendFactor = att.dstAlphaBlendFactor = factor(dst, false);
            att.colorBlendOp = att.alphaBlendOp = VK_BLEND_OP_ADD;
        }
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 1;
        cb.pAttachments = &att;
        const VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP,
                                      VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE};
        VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dy.dynamicStateCount = 4;
        dy.pDynamicStates = dyn;
        VkPipelineRenderingCreateInfo ri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        ri.colorAttachmentCount = 1;
        ri.pColorAttachmentFormats = onPicture ? &kColor : step == Step::ContactDepth ? &kNear : &kShade;
        ri.depthAttachmentFormat = draws ? kDepth : VK_FORMAT_UNDEFINED;
        VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        gp.pNext = &ri;
        gp.stageCount = 2;
        gp.pStages = stages;
        gp.pVertexInputState = &vi;
        gp.pInputAssemblyState = &ia;
        gp.pViewportState = &vp;
        gp.pRasterizationState = &rs;
        gp.pMultisampleState = &ms;
        gp.pDepthStencilState = &ds;
        gp.pColorBlendState = &cb;
        gp.pDynamicState = &dy;
        gp.layout = layout;
        VkPipeline p = VK_NULL_HANDLE;
        if (vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &gp, nullptr, &p) != VK_SUCCESS) return VK_NULL_HANDLE;
        pipelines[key] = p;
        return p;
    }

    // Render targets at `scale` times the native size; with scale > 1, a native-size
    // image receives the reduced frame and a second buffer reads the large picture back.
    // With `samples` the drawing has that many samples per pixel; `contact` adds what the shadow needs.
    bool target(uint32_t w, uint32_t h, unsigned scale, unsigned samples, bool contactShadow) {
        if (w == width && h == height && scale == targetScale && samples == targetSamples && contactShadow == targetContact && color.image)
            return true;
        freeTarget();
        destroy(readback);
        destroy(readbackHigh);
        destroy(reduced);
        width = w;
        height = h;
        targetScale = scale;
        targetSamples = samples;
        targetContact = contactShadow;
        const uint32_t W = w * scale, H = h * scale;
        const uint32_t each = contactSpacing(scale), across = (W + each - 1) / each, down = (H + each - 1) / each;
        constexpr VkImageUsageFlags drawnAndRead = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        const VkImageUsageFlags read = contactShadow ? VK_IMAGE_USAGE_SAMPLED_BIT : 0;
        if (!makeImage(color, W, H, 1, kColor, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_ASPECT_COLOR_BIT) ||
            !makeImage(depth, W, H, 1, kDepth, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | read, VK_IMAGE_ASPECT_DEPTH_BIT, samples) ||
            (samples > 1 && !makeImage(colorSamples, W, H, 1, kColor, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT, samples)) ||
            (contactShadow && (!makeImage(nearMap, across, down, 1, kNear, drawnAndRead, VK_IMAGE_ASPECT_COLOR_BIT) ||
                               !makeImage(shade, across, down, 1, kShade, drawnAndRead, VK_IMAGE_ASPECT_COLOR_BIT))) ||
            !makeBuffer(readback, VkDeviceSize(w) * h * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true)) {
            freeTarget(); // half made: the next picture starts again
            return false;
        }
        if (scale == 1) return true;
        if (makeImage(reduced, w, h, 1, kColor, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_ASPECT_COLOR_BIT) &&
               makeBuffer(readbackHigh, VkDeviceSize(W) * H * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true))
            return true;
        freeTarget();
        return false;
    }
};

static void barrier(VkCommandBuffer cmd, VkImage image, VkImageAspectFlags aspect, uint32_t levels, VkImageLayout from, VkImageLayout to,
                    VkPipelineStageFlags srcStage, VkAccessFlags srcAccess, VkPipelineStageFlags dstStage, VkAccessFlags dstAccess) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.oldLayout = from;
    b.newLayout = to;
    b.srcAccessMask = srcAccess;
    b.dstAccessMask = dstAccess;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {aspect, 0, levels, 0, 1};
    vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &b);
}

VulkanBackend::VulkanBackend() : s_(std::make_unique<State>()) {}
VulkanBackend::~VulkanBackend() = default;

VulkanProblem VulkanBackend::problem() const { return s_->problem; }
double VulkanBackend::cardSeconds() const { return s_->cardSeconds; }
double VulkanBackend::copySeconds() const { return s_->copySeconds; }

bool VulkanBackend::available() {
    if (!s_->tried) s_->ready = s_->init();
    return s_->ready;
}

std::string VulkanBackend::device() const { return s_->name; }

bool VulkanBackend::render(const RenderList& list, std::vector<uint32_t>& rgba) {
    std::vector<uint32_t> high;
    return renderHigh(list, {}, rgba, high);
}

unsigned VulkanBackend::maxSamples() const { return s_->maxSamples; }
unsigned VulkanBackend::maxAnisotropy() const { return s_->maxAnisotropy; }
uint64_t VulkanBackend::simplified() const { return s_->simplified; }

bool VulkanBackend::renderHigh(const RenderList& list, const Quality& quality, std::vector<uint32_t>& rgba,
                               std::vector<uint32_t>& high) {
    high.clear();
    if (!available()) return false;
    Quality q;
    q.scale = std::clamp(quality.scale, 1u, 4u);
    for (unsigned n = 2; n <= std::min(quality.samples, s_->maxSamples); n *= 2) q.samples = n;
    q.anisotropy = std::clamp(quality.anisotropy, 1u, s_->maxAnisotropy);
    q.contact = quality.contact;
    s_->problem = VulkanProblem::NoMemory; // what is left when no step below names another
    if (draw(list, q, rgba, high)) { s_->problem = VulkanProblem::None; return true; }
    // No memory for the enhancements, for example: the picture without them, still by the card.
    const Quality less{.scale = q.scale};
    if (q == less || !draw(list, less, rgba, high)) return false;
    ++s_->simplified;
    s_->problem = VulkanProblem::None;
    return true;
}

bool VulkanBackend::draw(const RenderList& list, const Quality& quality, std::vector<uint32_t>& rgba, std::vector<uint32_t>& high) {
    State& s = *s_;
    const unsigned scale = quality.scale, samples = quality.samples;
    const uint32_t w = list.frame.width, h = list.frame.height;
    // Everything solid is drawn before the translucent draws: the shadow goes between them.
    size_t solid = 0;
    while (solid < list.draws.size() && list.draws[solid].state.list != 2) ++solid;
    const bool contact = quality.contact && solid > 0;
    if (!w || !h || !s.target(w, h, scale, samples, quality.contact)) return false;
    if (quality.anisotropy > 1 && !s.clearTextures(quality.anisotropy, samples)) return false;
    const uint32_t W = w * scale, H = h * scale; // drawn size; vertices stay in native units

    ++s.frame;
    std::vector<PackedVertex> packed(list.vertices.size());
    for (size_t i = 0; i < packed.size(); ++i) {
        const auto& v = list.vertices[i];
        packed[i] = {v.x, v.y, v.z, v.u, v.v, v.base, v.offset};
    }
    if (packed.empty()) packed.push_back({});
    if (!s.ensureBuffer(s.vertices, packed.size() * sizeof(PackedVertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) return false;
    void* map = nullptr;
    vkMapMemory(s.device, s.vertices.memory, 0, VK_WHOLE_SIZE, 0, &map);
    std::memcpy(map, packed.data(), packed.size() * sizeof(PackedVertex));
    vkUnmapMemory(s.device, s.vertices.memory);

    FrameUniforms u{};
    auto rgbaOf = [](uint32_t argb, float* out) {
        out[0] = ((argb >> 16) & 255) / 255.f; out[1] = ((argb >> 8) & 255) / 255.f;
        out[2] = (argb & 255) / 255.f; out[3] = (argb >> 24) / 255.f;
    };
    rgbaOf(list.frame.fogColorTable, u.fogColorTable);
    rgbaOf(list.frame.fogColorVertex, u.fogColorVertex);
    u.fogDensity = list.frame.fogDensity;
    for (int i = 0; i < 128; ++i) u.fogTable[i] = list.frame.fogTable[size_t(i)];
    if (!s.ensureBuffer(s.uniforms, sizeof u, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT)) return false;
    vkMapMemory(s.device, s.uniforms.memory, 0, VK_WHOLE_SIZE, 0, &map);
    std::memcpy(map, &u, sizeof u);
    vkUnmapMemory(s.device, s.uniforms.memory);

    // Textures: index 0 is a white 1x1 for untextured draws; the others come
    // from the cache by content key, and only new ones are uploaded.
    Texture white;
    white.width = white.height = 1;
    white.levels = {{0xffffffffu}};
    struct Upload { const Texture* texture; Image* image; std::vector<VkBufferImageCopy> copies; };
    std::vector<Upload> uploads;
    std::vector<Image*> images(list.textures.size() + 1);
    if (!s.whiteUploaded) {
        if (!s.white.image && !s.makeImage(s.white, 1, 1, 1, kTexel, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                           VK_IMAGE_ASPECT_COLOR_BIT))
            return false;
        uploads.push_back({&white, &s.white, {}});
    }
    images[0] = &s.white;
    for (size_t i = 0; i < list.textures.size(); ++i) {
        const Texture& t = *list.textures[i];
        auto [it, added] = s.textures.try_emplace(t.key);
        it->second.lastUse = s.frame;
        if (!it->second.uploaded && it->second.queued != s.frame) { // new, or from a picture that failed before it was sent
            const auto make = [&, &image = it->second.image] {
                const bool made = s.makeImage(image, t.width, t.height, uint32_t(t.levels.size()), kTexel,
                                              VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
                if (!made) s.destroy(image);
                return made;
            };
            if (added) {
                bool made = make();
                if (!made) { s.releaseTextures(0); made = make(); } // the card's memory ended
                if (!made) {
                    s.textures.erase(t.key);
                    return false;
                }
                for (const auto& l : t.levels) it->second.bytes += l.size() * 4;
                s.textureBytes += it->second.bytes;
            }
            it->second.queued = s.frame;
            uploads.push_back({&t, &it->second.image, {}});
        }
        images[i + 1] = &it->second.image;
    }
    VkDeviceSize stagingSize = 0;
    for (const auto& up : uploads) for (const auto& l : up.texture->levels) stagingSize += l.size() * 4;
    if (stagingSize) {
        if (!s.ensureBuffer(s.staging, stagingSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) return false;
        vkMapMemory(s.device, s.staging.memory, 0, VK_WHOLE_SIZE, 0, &map);
        VkDeviceSize at = 0;
        for (auto& up : uploads) {
            const Texture* t = up.texture;
            for (uint32_t l = 0; l < t->levels.size(); ++l) {
                std::memcpy(static_cast<uint8_t*>(map) + at, t->levels[l].data(), t->levels[l].size() * 4);
                VkBufferImageCopy c{};
                c.bufferOffset = at;
                c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, l, 0, 1};
                c.imageExtent = {std::max(1u, t->width >> l), std::max(1u, t->height >> l), 1};
                up.copies.push_back(c);
                at += t->levels[l].size() * 4;
            }
        }
        vkUnmapMemory(s.device, s.staging.memory);
    }
    s.uploads += uploads.size();

    const uint32_t sets = uint32_t(list.draws.size()) + 3; // three for the contact shadow
    if (s.poolSets < sets) {
        if (s.descriptorPool) vkDestroyDescriptorPool(s.device, s.descriptorPool, nullptr);
        s.descriptorPool = VK_NULL_HANDLE;
        s.poolSets = std::max(sets * 2, 256u);
        VkDescriptorPoolSize sizes[2] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, s.poolSets * 2},
                                         {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, s.poolSets}};
        VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dp.maxSets = s.poolSets;
        dp.poolSizeCount = 2;
        dp.pPoolSizes = sizes;
        if (vkCreateDescriptorPool(s.device, &dp, nullptr, &s.descriptorPool) != VK_SUCCESS) { s.poolSets = 0; return false; }
    } else {
        vkResetDescriptorPool(s.device, s.descriptorPool, 0);
    }
    std::vector<VkDescriptorSetLayout> layouts(sets, s.setLayout);
    std::vector<VkDescriptorSet> descriptorSets(sets);
    {
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = s.descriptorPool;
        ai.descriptorSetCount = uint32_t(layouts.size());
        ai.pSetLayouts = layouts.data();
        if (vkAllocateDescriptorSets(s.device, &ai, descriptorSets.data()) != VK_SUCCESS) return false;
    }
    std::vector<VkPipeline> pipes(list.draws.size());
    const auto describe = [&](VkDescriptorSet set, VkSampler sampler, VkImageView view) {
        VkDescriptorImageInfo ii{sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorBufferInfo bi{s.uniforms.buffer, 0, sizeof u};
        VkWriteDescriptorSet writes[2]{};
        writes[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1,
                     VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &ii, nullptr, nullptr};
        writes[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1,
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &bi, nullptr};
        vkUpdateDescriptorSets(s.device, 2, writes, 0, nullptr);
    };
    for (size_t i = 0; i < list.draws.size(); ++i) {
        const auto& st = list.draws[i].state;
        pipes[i] = s.pipeline(st.blend, st.srcFactor, st.dstFactor, samples);
        if (!pipes[i]) return false;
        const size_t tex = st.textured && st.texture >= 0 ? size_t(st.texture) + 1 : 0;
        const int filter = st.linear ? 1 : 0;
        const int au = st.clampU ? 2 : st.flipU ? 1 : 0, av = st.clampV ? 2 : st.flipV ? 1 : 0;
        const size_t wrap = size_t(au * 3 + av);
        describe(descriptorSets[i], st.linear && quality.anisotropy > 1 ? s.clearSamplers[wrap] : s.samplers[size_t(filter) * 9 + wrap],
                 images[tex]->view);
    }
    VkPipeline nearPipe = VK_NULL_HANDLE, shadePipe = VK_NULL_HANDLE, shadeBlendPipe = VK_NULL_HANDLE;
    const VkDescriptorSet *const contactSets = &descriptorSets[list.draws.size()];
    const VkDescriptorSet depthSet = contactSets[0], nearSet = contactSets[1], shadeSet = contactSets[2];
    if (contact) {
        nearPipe = s.pipeline(State::Step::ContactDepth, false, 0, 0, samples);
        shadePipe = s.pipeline(State::Step::Contact, false, 0, 0, 1);
        shadeBlendPipe = s.pipeline(State::Step::ContactBlend, true, 0, 2, samples); // the picture times the light
        if (!nearPipe || !shadePipe || !shadeBlendPipe) return false;
        describe(depthSet, s.samplers[0], s.depth.view);
        describe(nearSet, s.samplers[0], s.nearMap.view);
        describe(shadeSet, s.samplers[0], s.shade.view);
        const VkDescriptorImageInfo full{s.samplers[0], s.depth.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, shadeSet, 2, 0, 1,
                                         VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &full, nullptr, nullptr};
        vkUpdateDescriptorSets(s.device, 1, &write, 0, nullptr);
    }

    VkCommandBuffer cmd = s.commands;
    vkResetCommandBuffer(cmd, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);
    for (const auto& up : uploads) {
        const uint32_t levels = uint32_t(up.texture->levels.size());
        barrier(cmd, up.image->image, VK_IMAGE_ASPECT_COLOR_BIT, levels, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
        vkCmdCopyBufferToImage(cmd, s.staging.buffer, up.image->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               uint32_t(up.copies.size()), up.copies.data());
        barrier(cmd, up.image->image, VK_IMAGE_ASPECT_COLOR_BIT, levels, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
    }
    barrier(cmd, s.color.image, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
    barrier(cmd, s.depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
    if (samples > 1)
        barrier(cmd, s.colorSamples.image, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
    VkRenderingAttachmentInfo ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    ca.imageView = samples > 1 ? s.colorSamples.view : s.color.view;
    ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    ca.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    ca.clearValue.color = {{0, 0, 0, 0}};
    VkRenderingAttachmentInfo da{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    da.imageView = s.depth.view;
    da.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    da.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    da.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    da.clearValue.depthStencil = {0.f, 0};
    VkRenderingInfo rinfo{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rinfo.renderArea = {{0, 0}, {W, H}};
    rinfo.layerCount = 1;
    rinfo.colorAttachmentCount = 1;
    rinfo.pColorAttachments = &ca;
    rinfo.pDepthAttachment = &da;
    const auto average = [&] { // the last drawing step leaves one sample per pixel
        if (samples == 1) return;
        ca.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
        ca.resolveImageView = s.color.view;
        ca.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        ca.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    };
    if (contact) da.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    else average();
    vkCmdBeginRendering(cmd, &rinfo);
    VkViewport viewport{0, 0, float(W), float(H), 0, 1};
    VkRect2D scissor{{0, 0}, {W, H}};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &scissor);
    VkDeviceSize zero = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &s.vertices.buffer, &zero);
    static const VkCompareOp ops[8] = {VK_COMPARE_OP_NEVER, VK_COMPARE_OP_LESS, VK_COMPARE_OP_EQUAL, VK_COMPARE_OP_LESS_OR_EQUAL,
                                       VK_COMPARE_OP_GREATER, VK_COMPARE_OP_NOT_EQUAL, VK_COMPARE_OP_GREATER_OR_EQUAL, VK_COMPARE_OP_ALWAYS};
    VkPipeline bound = VK_NULL_HANDLE;
    // Between the solid drawings and the translucent ones: a small copy of the depth, the light that reaches each of
    // its points, and then the picture times that light.
    const auto castContact = [&] {
        constexpr VkPipelineStageFlags depthStages = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        const uint32_t each = contactSpacing(scale);
        ContactConstants cc{float(W), float(H), kFocal * float(scale), kContactRadius, kContactStrength, 0, int32_t(each)};
        for (size_t i = 0; i < solid; ++i) if (list.draws[i].state.fog == 0) cc.fog = 1;
        const auto whole = [&](VkPipeline pipe, VkDescriptorSet set, const VkRenderingInfo& on) {
            const VkViewport view{0, 0, float(on.renderArea.extent.width), float(on.renderArea.extent.height), 0, 1};
            vkCmdBeginRendering(cmd, &on);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
            vkCmdSetViewport(cmd, 0, 1, &view);
            vkCmdSetScissor(cmd, 0, 1, &on.renderArea);
            vkCmdSetDepthCompareOp(cmd, VK_COMPARE_OP_ALWAYS);
            vkCmdSetDepthWriteEnable(cmd, VK_FALSE);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.layout, 0, 1, &set, 0, nullptr);
            vkCmdPushConstants(cmd, s.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof cc, &cc);
            vkCmdDraw(cmd, 3, 1, 0, 0);
            vkCmdEndRendering(cmd);
        };
        const auto step = [&](VkPipeline pipe, VkDescriptorSet set, const Image& to) { // into an image that the next step reads
            barrier(cmd, to.image, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
            VkRenderingAttachmentInfo la{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            la.imageView = to.view;
            la.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            la.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            la.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            VkRenderingInfo linfo = rinfo;
            linfo.renderArea.extent = {(W + each - 1) / each, (H + each - 1) / each};
            linfo.pColorAttachments = &la;
            linfo.pDepthAttachment = nullptr;
            whole(pipe, set, linfo);
            barrier(cmd, to.image, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
        };
        const auto afterDrawing = [&] { // what was drawn so far is under what comes next
            barrier(cmd, samples > 1 ? s.colorSamples.image : s.color.image, VK_IMAGE_ASPECT_COLOR_BIT, 1,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
        };
        vkCmdEndRendering(cmd);
        barrier(cmd, s.depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, 1, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, depthStages, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
        step(nearPipe, depthSet, s.nearMap);
        step(shadePipe, nearSet, s.shade);
        afterDrawing();
        ca.loadOp = da.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        VkRenderingInfo picture = rinfo;
        picture.pDepthAttachment = nullptr; // it is read
        whole(shadeBlendPipe, shadeSet, picture);
        afterDrawing();
        barrier(cmd, s.depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, 1, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, depthStages,
                VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
        da.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        average();
        vkCmdBeginRendering(cmd, &rinfo); // with the view of the whole picture, as the last step left it
        bound = VK_NULL_HANDLE;
    };
    for (size_t i = 0; i < list.draws.size(); ++i) {
        if (contact && i == solid) castContact();
        const auto& d = list.draws[i];
        const auto& st = d.state;
        if (pipes[i] != bound) { vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes[i]); bound = pipes[i]; }
        vkCmdSetDepthCompareOp(cmd, ops[st.depthMode & 7]);
        vkCmdSetDepthWriteEnable(cmd, st.depthWrite ? VK_TRUE : VK_FALSE);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.layout, 0, 1, &descriptorSets[i], 0, nullptr);
        PushConstants pc{float(w), float(h),
                         uint32_t(st.textured) | uint32_t(st.offset) << 1 | uint32_t(st.useAlpha) << 2 |
                             uint32_t(st.ignoreTextureAlpha) << 3 | uint32_t(st.shading & 3) << 4 | uint32_t(st.fog & 3) << 6 |
                             uint32_t(st.list & 7) << 8,
                         list.frame.alphaRef};
        vkCmdPushConstants(cmd, s.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof pc, &pc);
        vkCmdDraw(cmd, d.count, 1, d.first, 0);
    }
    if (contact && solid == list.draws.size()) castContact();
    vkCmdEndRendering(cmd);
    barrier(cmd, s.color.image, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_ACCESS_TRANSFER_READ_BIT);
    VkBufferImageCopy out{};
    out.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    out.imageExtent = {w, h, 1};
    if (scale == 1) {
        vkCmdCopyImageToBuffer(cmd, s.color.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s.readback.buffer, 1, &out);
    } else {
        // The large picture for display, then a filtered reduction to the native size for VRAM.
        VkBufferImageCopy big = out;
        big.imageExtent = {W, H, 1};
        vkCmdCopyImageToBuffer(cmd, s.color.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s.readbackHigh.buffer, 1, &big);
        barrier(cmd, s.reduced.image, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.srcOffsets[1] = {int32_t(W), int32_t(H), 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.dstOffsets[1] = {int32_t(w), int32_t(h), 1};
        vkCmdBlitImage(cmd, s.color.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s.reduced.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       1, &blit, VK_FILTER_LINEAR);
        barrier(cmd, s.reduced.image, VK_IMAGE_ASPECT_COLOR_BIT, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
        vkCmdCopyImageToBuffer(cmd, s.reduced.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s.readback.buffer, 1, &out);
    }
    if (vkEndCommandBuffer(cmd) != VK_SUCCESS) return false;
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    vkResetFences(s.device, 1, &s.fence);
    using Clock = std::chrono::steady_clock;
    const auto sent = Clock::now();
    VkResult done = vkQueueSubmit(s.queue, 1, &si, s.fence);
    if (done == VK_SUCCESS) done = vkWaitForFences(s.device, 1, &s.fence, VK_TRUE, 5'000'000'000ull);
    const auto drawn = Clock::now();
    s.cardSeconds += std::chrono::duration<double>(drawn - sent).count();
    if (done != VK_SUCCESS) {
        if (done == VK_ERROR_DEVICE_LOST) s.problem = VulkanProblem::CardLost;
        else if (done == VK_TIMEOUT) s.problem = VulkanProblem::NoAnswer;
        return false;
    }
    if (!uploads.empty() && uploads.front().image == &s.white) s.whiteUploaded = true;
    for (size_t i = 0; i < list.textures.size(); ++i) s.textures[list.textures[i]->key].uploaded = true;
    // The GPU is idle here: textures unused for 600 frames are released, or the ones unused now over the budget.
    if (s.textureBytes > State::kTextureBudget) s.releaseTextures(2);
    else if (s.frame % 64 == 0) s.releaseTextures(600);
    auto invalidate = [&](const Buffer& b) {
        if (b.coherent) return;
        VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
        range.memory = b.memory;
        range.size = VK_WHOLE_SIZE;
        vkInvalidateMappedMemoryRanges(s.device, 1, &range);
    };
    rgba.resize(size_t(w) * h);
    vkMapMemory(s.device, s.readback.memory, 0, VK_WHOLE_SIZE, 0, &map);
    invalidate(s.readback);
    std::memcpy(rgba.data(), map, rgba.size() * 4);
    vkUnmapMemory(s.device, s.readback.memory);
    if (scale > 1) {
        high.resize(size_t(W) * H);
        vkMapMemory(s.device, s.readbackHigh.memory, 0, VK_WHOLE_SIZE, 0, &map);
        invalidate(s.readbackHigh);
        std::memcpy(high.data(), map, high.size() * 4);
        vkUnmapMemory(s.device, s.readbackHigh.memory);
    }
    s.copySeconds += std::chrono::duration<double>(Clock::now() - drawn).count();
    return true;
}

} // namespace ib::native::render
