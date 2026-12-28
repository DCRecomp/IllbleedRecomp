// SPDX-License-Identifier: MIT
// The vulkan-1.dll of the vulkan_missing test: every function of the list in vk_loader.hpp is this one.
extern "C" int refuse() { return -9; } // VK_ERROR_INCOMPATIBLE_DRIVER
