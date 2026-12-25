// SPDX-License-Identifier: MIT
#pragma once
// Vulkan renderer of the command list (IB13): offscreen colour and depth
// targets, one pipeline per blend mode, dynamic depth test and write
// (Vulkan 1.3), textures uploaded with their mipmap levels, read back as RGBA8.
#include "ib/render_list.hpp"

#include <memory>
#include <string>

namespace ib::native::render {

class VulkanBackend final : public Backend {
public:
    VulkanBackend();
    ~VulkanBackend() override;
    const char* name() const override { return "vulkan"; }
    // Creates the device on first use; false when no suitable GPU exists.
    bool available();
    bool render(const RenderList& list, std::vector<uint32_t>& rgba) override;
    bool renderHigh(const RenderList& list, const Quality& quality, std::vector<uint32_t>& rgba,
                    std::vector<uint32_t>& high) override;
    std::string device() const;
    // What this card has of the enhancements (IB17.4); 1 when it has not. Valid after available().
    unsigned maxSamples() const;
    unsigned maxAnisotropy() const;
    // Pictures that the card could only draw without the enhancements asked for (its memory ended, for example).
    uint64_t simplified() const;

private:
    bool draw(const RenderList& list, const Quality& quality, std::vector<uint32_t>& rgba, std::vector<uint32_t>& high);
    struct State;
    std::unique_ptr<State> s_;
};

} // namespace ib::native::render
