// SPDX-License-Identifier: MIT
#pragma once
// Render command list (IB13): one frame of the PowerVR2 display list in a
// form both renderers execute: triangles in draw order with screen
// coordinates, 1/w, texture coordinates and colours, per-draw state and the
// textures already decoded to RGBA8 with their mipmap levels.
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace ib::native::render {

struct Vertex {
    float x = 0, y = 0, z = 0, u = 0, v = 0;
    uint32_t base = 0, offset = 0; // ARGB8888
};

struct Texture {
    uint32_t width = 0, height = 0;
    std::vector<std::vector<uint32_t>> levels; // ARGB8888, level 0 largest
    // Identity of the decoded content (source bytes, format, palette): equal
    // keys mean equal texels, so a backend can keep the uploaded copy.
    uint64_t key = 0;
};

struct DrawState {
    uint8_t list = 0;        // 0 opaque, 2 translucent, 4 punch-through
    uint8_t depthMode = 7;   // 0 never ... 7 always (new <op> stored, larger 1/w is nearer)
    bool depthWrite = true;
    bool blend = false;
    uint8_t srcFactor = 1, dstFactor = 0; // PowerVR2 blend instructions 0-7
    bool textured = false, offset = false, useAlpha = false, ignoreTextureAlpha = false;
    uint8_t shading = 0;     // texture/shading instruction 0-3
    uint8_t fog = 2;         // 0 table, 1 vertex, 2 none, 3 table mode 2
    bool linear = false, clampU = false, clampV = false, flipU = false, flipV = false;
    int texture = -1;        // index in RenderList::textures
};

struct Draw {
    DrawState state;
    uint32_t first = 0, count = 0; // vertices, three per triangle, front-facing order resolved
};

struct FrameParams {
    uint32_t width = 640, height = 480;
    float alphaRef = 0;          // punch-through reference, 0..255
    uint32_t fogColorTable = 0, fogColorVertex = 0;
    float fogDensity = 1;
    std::array<uint16_t, 128> fogTable{};
};

struct RenderList {
    FrameParams frame;
    std::vector<Vertex> vertices;
    std::vector<Draw> draws;
    // Shared with the decoder's cache: unchanged textures are not decoded again.
    std::vector<std::shared_ptr<const Texture>> textures;
};

// How a picture for the window is drawn (IB14, IB17.4). With everything at its first value it is the console's.
struct Quality {
    unsigned scale = 1;      // internal resolution: this many pixels per column and row, 1 to 4
    unsigned samples = 1;    // smoothing of the edges and of the cut-out textures: samples per pixel, 1, 2, 4 or 8
    unsigned anisotropy = 1; // clear textures on surfaces seen at an angle: 1 (the console's filter) to 16
    bool contact = false;    // soft shadow where things touch the floor and the walls
    bool plain() const { return scale <= 1 && samples <= 1 && anisotropy <= 1 && !contact; }
    bool operator==(const Quality&) const = default;
};

// A renderer that executes a list into RGBA8 pixels (byte order R, G, B, A),
// width x height. Returns false when it cannot run (the caller falls back).
class Backend {
public:
    virtual ~Backend() = default;
    virtual const char* name() const = 0;
    virtual bool render(const RenderList& list, std::vector<uint32_t>& rgba) = 0;
    // Draws the frame with more quality than the console's. `rgba` gets the native-size
    // pixels (reduced from the large picture) and, with a scale above 1, `high` gets the large
    // picture for display (width * scale x height * scale). A backend leaves out what it does not
    // have; one without any of it renders as the console and leaves `high` empty.
    virtual bool renderHigh(const RenderList& list, const Quality& quality, std::vector<uint32_t>& rgba,
                            std::vector<uint32_t>& high) {
        (void)quality;
        high.clear();
        return render(list, rgba);
    }
};

} // namespace ib::native::render
