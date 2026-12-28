// SPDX-License-Identifier: MIT
// A PC whose Vulkan driver does not work: the game must know that the card does not draw, and why. A vulkan-1.dll made for
// this test sits beside the program, so Windows takes it instead of the real one; it refuses every call.
#include "ib/vulkan_backend.hpp"

#include <iostream>
#include <vector>

int main() {
    using ib::native::VulkanProblem;
    ib::native::render::VulkanBackend vulkan;
    if (vulkan.problem() != VulkanProblem::None) { std::cerr << "FAIL: a problem before trying\n"; return 1; }
    if (vulkan.available()) { std::cerr << "FAIL: the real Vulkan answered\n"; return 1; }
    const auto why = vulkan.problem();
    if (why != VulkanProblem::NoInstance) { std::cerr << "FAIL: wrong reason for the software drawing (" << int(why) << ")\n"; return 1; }
    std::vector<uint32_t> picture;
    if (vulkan.render({}, picture) || vulkan.problem() != why) { std::cerr << "FAIL: the reason changed\n"; return 1; }
    std::cout << "no Vulkan: " << ib::native::problemText(why).log << '\n';
    return 0;
}
