// SPDX-License-Identifier: MIT
#include "ib/software_render.hpp"

#include <array>
#include <chrono>
#include <iostream>
#include <string_view>
#include <utility>

int main(int argc, char** argv) {
    using namespace ib::native;
    constexpr Pixel background = 0x102030ff;
    constexpr Pixel first = 0xff0000ff;
    constexpr Pixel second = 0x00ff00ff;
    constexpr std::array<RenderCommand, 4> commands{
        ClearFrame{background}, FillRectangle{-1, -1, 2, 2, first},
        FillRectangle{1, 1, 4, 3, second}, FillRectangle{3, 0, 1, 2, 0},
    };
    constexpr std::array expected{first, first, background, first, second, second};
    std::array<Pixel, 6> pixels{};
    if (!renderSoftware(pixels, 3, 2, commands) || pixels != expected ||
        renderSoftware(pixels, 2, 2, commands) || pixels != expected ||
        renderSoftware(pixels, 0, 2, commands)) {
        std::cerr << "software frame differs from expected pixels\n";
        return 1;
    }
    pixels.fill(0);
    if (!renderFrame(pixels, 3, 2, commands) || pixels != expected) return 1;
    if (argc == 2 && std::string_view(argv[1]) == "fallback") {
        pixels.fill(first);
        const auto before = pixels;
        if (renderVulkan(pixels, 3, 2, commands) || pixels != before ||
            !renderFrame(pixels, 3, 2, commands) || pixels != expected) return 1;
    }
    if (argc == 2 && std::string_view(argv[1]) == "vulkan") {
        if (renderVulkan(pixels, 2, 2, commands) || pixels != expected) return 1;
        using Clock = std::chrono::steady_clock;
        auto measure = [](auto render, auto& frame, auto commands) {
            const auto start = Clock::now();
            const auto ok = render(frame, 3, 2, commands);
            return std::pair{ok, std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start)};
        };
        constexpr std::array<RenderCommand, 1> overlay{FillRectangle{1, 1, 3, 3, second}};
        auto cpu = pixels;
        auto gpu = pixels;
        cpu.fill(first);
        gpu.fill(first);
        const auto [cpuOk, cpuTime] = measure(renderSoftware, cpu, overlay);
        const auto [gpuOk, gpuTime] = measure(renderVulkan, gpu, overlay);
        if (!cpuOk || !gpuOk || cpu != gpu || gpu[0] != first || gpu[5] != second) {
            std::cerr << "Vulkan and software buffers differ or Vulkan is unavailable\n";
            return 1;
        }
        gpu.fill(0);
        if (!renderVulkan(gpu, 3, 2, commands) || gpu != expected) return 1;
        std::cout << "Single frame with warm Vulkan device, nanoseconds: software="
                  << cpuTime.count() << " Vulkan=" << gpuTime.count() << '\n';
    }
}
