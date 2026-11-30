// SPDX-License-Identifier: MIT
#pragma once

#include "ib/software_render.hpp"
#include <windef.h>

namespace ib::native {

// Draws a completed frame into a Windows paint DC. The caller owns the DC.
bool presentWindowsFrame(HDC dc, int targetWidth, int targetHeight,
                         std::span<const Pixel> pixels, int width, int height);

}
