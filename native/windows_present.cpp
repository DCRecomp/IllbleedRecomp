// SPDX-License-Identifier: MIT
#include <windows.h>
#include "ib/windows_present.hpp"

#include <vector>

namespace ib::native {

bool presentWindowsFrame(HDC dc, int targetWidth, int targetHeight,
                         std::span<const Pixel> pixels, int width, int height) {
    if (!dc || targetWidth <= 0 || targetHeight <= 0 || width <= 0 || height <= 0) return false;
    const auto stride = static_cast<std::size_t>(width);
    if (pixels.size() / stride != static_cast<std::size_t>(height) || pixels.size() % stride) return false;
    RECT clip{};
    const int clipType = GetClipBox(dc, &clip);
    if (clipType == NULLREGION) return true;
    if (clipType == ERROR) return false;

    std::vector<Pixel> rgb;
    rgb.reserve(pixels.size());
    for (const auto pixel : pixels) rgb.push_back(pixel >> 8);

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    return StretchDIBits(dc, 0, 0, targetWidth, targetHeight, 0, 0, width, height,
                         rgb.data(), &info, DIB_RGB_COLORS, SRCCOPY) > 0;
}

}
