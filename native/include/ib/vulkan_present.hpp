// SPDX-License-Identifier: MIT
#pragma once
// Vulkan presentation of the game window (IB14 performance): each displayed
// field is uploaded once and scaled on the GPU into the window's swapchain,
// kept at its shape (4:3 or 16:9) with black borders or stretched. Mailbox presentation (no tearing, no wait
// for the monitor) when the driver offers it, unless vsync is requested.
// The caller falls back to GDI when available() is false.
#include <cstdint>
#include <memory>
#include <string>

namespace ib::native {

class VulkanPresenter {
public:
    // window and instance are the Win32 HWND and HINSTANCE.
    VulkanPresenter(void* window, void* instance);
    ~VulkanPresenter();
    VulkanPresenter(const VulkanPresenter&) = delete;
    VulkanPresenter& operator=(const VulkanPresenter&) = delete;

    bool available() const;
    std::string device() const;
    // RGBA8 pixels (byte order R, G, B, A), width x height; empty = black.
    // Returns false when the frame could not be shown (the caller may use GDI).
    // `content` (nonzero) identifies the pixels: the same value as the last call
    // reuses the uploaded picture instead of sending it to the GPU again.
    // `wide`: a 16:9 picture, not a 4:3 one.
    bool present(const uint32_t* rgba, uint32_t width, uint32_t height, uint64_t content = 0, bool wide = false);
    // The window changed size: the swapchain is rebuilt on the next frame.
    void resized();
    // FIFO (wait for the monitor) instead of mailbox/immediate.
    void setVsync(bool on);
    // Linear (smooth) or nearest (sharp pixels) scaling.
    void setSmooth(bool on);
    // Fill the window instead of keeping the shape of the picture.
    void setStretch(bool on);

    // For the log: how the pictures reach the monitor now ("mailbox", "immediate" or "fifo"; "none" before the first
    // one), at what size, how many times that was made again, and the time spent waiting for the card and the monitor.
    std::string mode() const;
    uint64_t rebuilds() const;
    double waitSeconds() const;
    // The step that failed and the Vulkan answer, after available() or present() said no.
    std::string problem() const;

private:
    struct State;
    std::unique_ptr<State> s_;
};

} // namespace ib::native
