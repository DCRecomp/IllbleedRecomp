// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace ib::pvr {

// One vertex after colour resolution. z holds 1/w as sent to the TA.
struct Vertex {
    float x = 0, y = 0, z = 0, u = 0, v = 0;
    uint32_t base = 0, offset = 0; // ARGB8888
};

// A polygon strip, or a sprite expanded to four vertices (A, B, D, C order
// so that it forms a two-triangle strip).
struct Strip {
    uint32_t list = 0, pcw = 0, isp = 0, tsp = 0, tcw = 0;
    std::vector<Vertex> vertices;
};

struct DisplayList {
    std::vector<Strip> strips;
    uint64_t modifierVolumes = 0, ignored = 0;
};

// Tile Accelerator input decoder (polygon path of the TA FIFO). It consumes
// 32-byte transfer units and returns Holly interrupt bits for list ends.
class TaDecoder {
public:
    void init();
    uint32_t write(const uint32_t* unit);
    const DisplayList& list() const { return list_; }
    DisplayList take();

private:
    enum class Mode { None, Polygon, Sprite, Modifier };
    DisplayList list_;
    uint32_t current_ = 7;
    Mode mode_ = Mode::None;
    uint32_t pcw_ = 0, isp_ = 0, tsp_ = 0, tcw_ = 0;
    float face_[4] = {}, faceOffset_[4] = {};
    uint32_t spriteBase_ = 0, spriteOffset_ = 0;
    bool vertex64_ = false, global64_ = false, pending_ = false;
    std::array<uint32_t, 16> buffer_{};
    bool stripOpen_ = false;

    uint32_t process(const uint32_t* p);
    void global(const uint32_t* p);
    void vertex(const uint32_t* p);
    Strip& openStrip();
};

} // namespace ib::pvr
