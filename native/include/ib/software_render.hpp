// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <span>
#include <variant>

namespace ib::native {

using Pixel = std::uint32_t; // Numeric RGBA8, with red in the most significant byte.

struct ClearFrame {
    Pixel color;
};

struct FillRectangle {
    int left, top, right, bottom; // Half-open pixel bounds.
    Pixel color;
};

using RenderCommand = std::variant<ClearFrame, FillRectangle>;

// Executes commands in order on a tightly packed buffer. Invalid dimensions
// return false without changing the destination.
bool renderSoftware(std::span<Pixel> pixels, int width, int height,
                    std::span<const RenderCommand> commands);

// Returns false on unavailable Vulkan or a rendering error, leaving pixels intact.
bool renderVulkan(std::span<Pixel> pixels, int width, int height,
                  std::span<const RenderCommand> commands);

bool renderFrame(std::span<Pixel> pixels, int width, int height,
                 std::span<const RenderCommand> commands);

}
