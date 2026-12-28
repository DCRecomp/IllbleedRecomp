// SPDX-License-Identifier: MIT
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#define VK_USE_PLATFORM_WIN32_KHR
#else
#include <dlfcn.h>
#endif
#include "ib/vk_loader.hpp"

#include <mutex>

#define IB_VK_DEFINE(name) PFN_##name name = nullptr;
IB_VK_FUNCTIONS(IB_VK_DEFINE)
#undef IB_VK_DEFINE
#ifdef VK_USE_PLATFORM_WIN32_KHR
PFN_vkCreateWin32SurfaceKHR vkCreateWin32SurfaceKHR = nullptr;
#endif

namespace ib::native {

static bool tooOld = false;
bool vulkanTooOld() { return tooOld; }

bool loadVulkan() {
    static std::once_flag once;
    static bool loaded = false;
    std::call_once(once, [] {
#ifdef _WIN32
        HMODULE library = LoadLibraryW(L"vulkan-1.dll");
        if (!library) return;
        auto find = [library](const char* name) { return reinterpret_cast<void*>(GetProcAddress(library, name)); };
#else
        void* library = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!library) return;
        auto find = [library](const char* name) { return dlsym(library, name); };
#endif
        bool all = true;
#define IB_VK_LOAD(name)                                              \
    name = reinterpret_cast<PFN_##name>(find(#name));                 \
    all = all && name != nullptr;
        IB_VK_FUNCTIONS(IB_VK_LOAD)
#undef IB_VK_LOAD
#ifdef VK_USE_PLATFORM_WIN32_KHR
        vkCreateWin32SurfaceKHR = reinterpret_cast<PFN_vkCreateWin32SurfaceKHR>(find("vkCreateWin32SurfaceKHR"));
        all = all && vkCreateWin32SurfaceKHR != nullptr;
#endif
        loaded = all;
        tooOld = !all;
    });
    return loaded;
}

} // namespace ib::native
