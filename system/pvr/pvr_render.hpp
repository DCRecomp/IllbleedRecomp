// SPDX-License-Identifier: MIT
#pragma once

#include "ib/render_list.hpp"
#include "pvr_ta.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ib::native::render { class TextureReplacer; }

namespace ib::pvr {

struct RenderStats {
    uint32_t width = 0, height = 0, triangles = 0, culled = 0;
    uint32_t unsupportedTextures = 0, fogTable = 0, sortedTranslucent = 0, modifierVolumes = 0;
    const char* backend = "software";
    uint32_t fallbacks = 0; // frames the selected backend could not render
    // The large picture, when there is one: columns added on each side of the console's picture and pixels per column.
    uint32_t side = 0, highScale = 1;
    double textureSeconds = 0; // host time putting texture replacements in the list
};

using RegisterRead = std::function<uint32_t(uint32_t physical)>;

// Software model of the PowerVR2 ISP/TSP for a display list received by the
// TA. It reads textures and the background plane from VRAM (32-bit area byte
// order) and writes the frame into VRAM with FB_W_CTRL, as the reference
// emulator does when it emulates the framebuffer.
// With a backend (IB13), the frame is converted to a render command list and
// executed by it; when it cannot run, the software model renders the frame.
RenderStats render(const DisplayList& list, const RegisterRead& reg, std::vector<uint8_t>& vram,
                   native::render::Backend* backend = nullptr);

// Changes the command list before a backend executes it (IB17). The software model has no command list: it
// always draws the console's frame.
using RenderEdit = std::function<void(native::render::RenderList&)>;

// The same render in two halves, for a render that runs beside the CPU:
// the pixels (reads VRAM, writes nothing), then their write into VRAM.
// `high` gets the picture for the window when it is not the console's: with another `quality`, with `side` more
// columns on each side (wide_picture.hpp), or both. `pixels` is always the size of the console's picture.
RenderStats renderPixels(const DisplayList& list, const RegisterRead& reg, const std::vector<uint8_t>& vram,
                         native::render::Backend* backend, std::vector<uint32_t>& pixels,
                         const native::render::Quality& quality = {},
                         std::vector<uint32_t>* high = nullptr, const RenderEdit& edit = {},
                         uint32_t side = 0, native::render::TextureReplacer* replacements = nullptr);
void writeFrame(const RegisterRead& reg, std::vector<uint8_t>& vram, const std::vector<uint32_t>& pixels,
                const RenderStats& stats);
// VRAM bytes [first, last) that writeFrame can touch; false when the target
// is a texture (scattered through the 64-bit path) or wraps around VRAM.
bool frameWriteRange(const RegisterRead& reg, const RenderStats& stats, uint32_t& first, uint32_t& last);

// The command list of a frame and the software model's pixels for it
// (RGBA8, width x height), without touching VRAM.
native::render::RenderList buildRenderList(const DisplayList& list, const RegisterRead& reg, const std::vector<uint8_t>& vram);
std::vector<uint32_t> renderSoftware(const DisplayList& list, const RegisterRead& reg, const std::vector<uint8_t>& vram,
                                     uint32_t& width, uint32_t& height);

// Reads the displayed framebuffer (FB_R_*) as RGBA8888, the same layout as
// the reference capture. Returns false if the output is disabled or blanked.
bool readFramebuffer(const RegisterRead& reg, const std::vector<uint8_t>& vram, bool oddField,
                     std::vector<uint32_t>& rgba, int& width, int& height);

} // namespace ib::pvr
