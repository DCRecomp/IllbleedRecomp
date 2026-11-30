// SPDX-License-Identifier: MIT
#include <windows.h>
#include "ib/windows_present.hpp"

#include <array>
#include <string_view>

namespace {
using namespace ib::native;
constexpr int width = 320, height = 200;
std::array<Pixel, width * height> frame{};

bool testPaint(HWND window) {
    const auto windowDc = GetDC(window);
    if (!windowDc) return false;
    const bool painted = presentWindowsFrame(windowDc, width, height, frame, width, height);
    const auto memoryDc = CreateCompatibleDC(windowDc);
    const auto bitmap = CreateCompatibleBitmap(windowDc, width, height);
    bool matched = false;
    if (memoryDc && bitmap) {
        const auto previous = SelectObject(memoryDc, bitmap);
        if (previous && previous != HGDI_ERROR) {
            matched = presentWindowsFrame(memoryDc, width, height, frame, width, height) &&
                      GetPixel(memoryDc, 10, 10) == RGB(0x10, 0x20, 0x30) &&
                      GetPixel(memoryDc, 30, 30) == RGB(0x16, 0xef, 0x88) &&
                      GetPixel(memoryDc, 160, 70) == RGB(0xf9, 0x57, 0x38);
            SelectObject(memoryDc, previous);
        }
    }
    if (bitmap) DeleteObject(bitmap);
    if (memoryDc) DeleteDC(memoryDc);
    ReleaseDC(window, windowDc);
    return painted && matched;
}

LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_PAINT) {
        PAINTSTRUCT paint{};
        const auto dc = BeginPaint(window, &paint);
        RECT area{};
        if (GetClientRect(window, &area) && area.right > 0 && area.bottom > 0 &&
            !presentWindowsFrame(dc, area.right, area.bottom, frame, width, height)) {
            PostQuitMessage(1);
        }
        EndPaint(window, &paint);
        return 0;
    }
    if (message == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR arguments, int show) {
    using namespace ib::native;
    constexpr std::array<RenderCommand, 3> commands{
        ClearFrame{0x102030ff}, FillRectangle{20, 20, 200, 110, 0x16ef88ff},
        FillRectangle{140, 60, 300, 170, 0xf95738ff},
    };
    if (!renderFrame(frame, width, height, commands)) return 1;

    WNDCLASSW windowClass{};
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = windowProc;
    windowClass.hInstance = instance;
    windowClass.lpszClassName = L"IBRenderPreview";
    if (!RegisterClassW(&windowClass)) return 1;
    const auto window = CreateWindowExW(0, windowClass.lpszClassName, L"IB13 - Render Preview",
                                      WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 640, 430,
                                      nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    std::string_view options(arguments);
    const auto last = options.find_last_not_of(" \t");
    if (last != std::string_view::npos) options.remove_suffix(options.size() - last - 1);
    if (options == "--smoke") {
        const bool drew = testPaint(window);
        DestroyWindow(window);
        return drew ? 0 : 1;
    }
    ShowWindow(window, show);
    MSG message{};
    int result;
    while ((result = GetMessageW(&message, nullptr, 0, 0)) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return result == -1 ? 1 : static_cast<int>(message.wParam);
}
