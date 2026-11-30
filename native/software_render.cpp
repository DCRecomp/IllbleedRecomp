// SPDX-License-Identifier: MIT
#include "ib/software_render.hpp"

#include <algorithm>
#include <cstddef>

namespace ib::native {

#ifndef IB_ENABLE_VULKAN
bool renderVulkan(std::span<Pixel>, int, int, std::span<const RenderCommand>) { return false; }
#endif

bool renderFrame(std::span<Pixel> pixels, int width, int height,
                 std::span<const RenderCommand> commands) {
    return renderVulkan(pixels, width, height, commands) ||
           renderSoftware(pixels, width, height, commands);
}

bool renderSoftware(std::span<Pixel> pixels, int width, int height,
                    std::span<const RenderCommand> commands) {
    if (width <= 0 || height <= 0) return false;
    const auto stride = static_cast<std::size_t>(width);
    if (pixels.size() / stride != static_cast<std::size_t>(height) ||
        pixels.size() % stride != 0) return false;

    for (const auto& command : commands) {
        if (const auto* clear = std::get_if<ClearFrame>(&command)) {
            std::ranges::fill(pixels, clear->color);
            continue;
        }
        const auto& rectangle = std::get<FillRectangle>(command);
        const int left = std::clamp(rectangle.left, 0, width);
        const int right = std::clamp(rectangle.right, 0, width);
        const int top = std::max(rectangle.top, 0);
        const int bottom = std::min(rectangle.bottom, height);
        if (left >= right) continue;
        for (int row = top; row < bottom; ++row) {
            const auto offset = static_cast<std::size_t>(row) * stride + left;
            std::ranges::fill(pixels.subspan(offset, right - left), rectangle.color);
        }
    }
    return true;
}

}
