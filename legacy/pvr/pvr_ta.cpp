// SPDX-License-Identifier: MIT
#include "pvr_ta.hpp"

#include <algorithm>
#include <bit>
#include <cstring>

namespace ib::pvr {
namespace {
constexpr uint32_t kListEndIrq[5] = {1u << 7, 1u << 8, 1u << 9, 1u << 10, 1u << 21};

float f32(uint32_t bits) { return std::bit_cast<float>(bits); }

// Same saturation as the reference TA decoder: clamp, scale, truncate.
uint32_t sat8(float v) {
    if (v != v) return 255;
    return uint32_t(std::min(1.f, std::max(0.f, v)) * 255.f);
}
uint32_t argb(float a, float r, float g, float b) {
    return sat8(a) << 24 | sat8(r) << 16 | sat8(g) << 8 | sat8(b);
}
// Face colour scaled by a vertex intensity, alpha kept from the face colour.
uint32_t intensity(const float* face, float level) {
    const uint32_t i = sat8(level);
    const uint32_t r = sat8(face[1]) * i / 256, g = sat8(face[2]) * i / 256, b = sat8(face[3]) * i / 256;
    return sat8(face[0]) << 24 | r << 16 | g << 8 | b;
}
void uv16(Vertex& v, uint32_t packed) {
    v.u = f32(packed & 0xffff0000u);
    v.v = f32(packed << 16);
}
uint32_t listOf(uint32_t current, uint32_t pcw) { return current == 7 ? (pcw >> 24) & 7 : current; }
bool globalIs64(uint32_t pcw) {
    const uint32_t col = (pcw >> 4) & 3;
    return col == 2 && (pcw & (1u << 6) || pcw & (1u << 2));
}
}

void TaDecoder::init() {
    list_ = {};
    current_ = 7;
    mode_ = Mode::None;
    pending_ = stripOpen_ = false;
}

DisplayList TaDecoder::take() {
    DisplayList out = std::move(list_);
    list_ = {};
    return out;
}

uint32_t TaDecoder::write(const uint32_t* unit) {
    if (pending_) {
        std::memcpy(buffer_.data() + 8, unit, 32);
        pending_ = false;
        return process(buffer_.data());
    }
    const uint32_t pcw = unit[0], type = pcw >> 29;
    bool wide = false;
    if (type == 7) wide = vertex64_;
    else if (type == 4) {
        const uint32_t list = listOf(current_, pcw);
        wide = list != 1 && list != 3 && globalIs64(pcw);
    }
    if (wide) {
        std::memcpy(buffer_.data(), unit, 32);
        pending_ = true;
        return 0;
    }
    return process(unit);
}

uint32_t TaDecoder::process(const uint32_t* p) {
    const uint32_t pcw = p[0];
    switch (pcw >> 29) {
    case 0: {
        const uint32_t list = listOf(current_, pcw);
        current_ = 7;
        mode_ = Mode::None;
        stripOpen_ = false;
        return list < 5 ? kListEndIrq[list] : 0;
    }
    case 1: case 2:
        return 0; // User tile clip and object list set do not change the drawn image here.
    case 4:
        current_ = listOf(current_, pcw);
        if (current_ == 1 || current_ == 3) {
            mode_ = Mode::Modifier;
            vertex64_ = true;
        } else {
            global(p);
        }
        return 0;
    case 5:
        current_ = listOf(current_, pcw);
        mode_ = Mode::Sprite;
        pcw_ = pcw;
        isp_ = (p[1] & ~(0xfu << 22)) | ((pcw & 0xfu) << 22);
        tsp_ = p[2];
        tcw_ = p[3];
        spriteBase_ = p[4];
        spriteOffset_ = p[5];
        vertex64_ = true;
        stripOpen_ = false;
        return 0;
    case 7:
        vertex(p);
        return 0;
    default:
        ++list_.ignored;
        return 0;
    }
}

void TaDecoder::global(const uint32_t* p) {
    mode_ = Mode::Polygon;
    pcw_ = p[0];
    // The TA takes texture, offset, Gouraud and 16-bit UV from the parameter control word.
    isp_ = (p[1] & ~(0xfu << 22)) | ((pcw_ & 0xfu) << 22);
    tsp_ = p[2];
    tcw_ = p[3];
    const uint32_t col = (pcw_ >> 4) & 3;
    const bool tex = pcw_ & 8, vol = pcw_ & 64, off = pcw_ & 4;
    if (col == 2) {
        const uint32_t* face = vol || off ? p + 8 : p + 4;
        for (int i = 0; i < 4; ++i) face_[i] = f32(face[i]);
        if (!vol && off) for (int i = 0; i < 4; ++i) faceOffset_[i] = f32(p[12 + i]);
    }
    vertex64_ = (tex && col == 1) || (vol && tex);
    stripOpen_ = false;
}

Strip& TaDecoder::openStrip() {
    if (!stripOpen_) {
        list_.strips.push_back({current_, pcw_, isp_, tsp_, tcw_, {}});
        stripOpen_ = true;
    }
    return list_.strips.back();
}

void TaDecoder::vertex(const uint32_t* p) {
    if (mode_ == Mode::Modifier) { ++list_.modifierVolumes; return; }
    if (mode_ == Mode::None) { ++list_.ignored; return; }
    if (mode_ == Mode::Sprite) {
        Vertex a, b, c, d;
        a.x = f32(p[1]); a.y = f32(p[2]); a.z = f32(p[3]);
        b.x = f32(p[4]); b.y = f32(p[5]); b.z = f32(p[6]);
        c.x = f32(p[7]); c.y = f32(p[8]); c.z = f32(p[9]);
        d.x = f32(p[10]); d.y = f32(p[11]);
        if (pcw_ & 8) { uv16(a, p[13]); uv16(b, p[14]); uv16(c, p[15]); }
        // D lies on the plane through A, B and C; solve for its depth and UV.
        const float abx = b.x - a.x, aby = b.y - a.y, acx = c.x - a.x, acy = c.y - a.y;
        const float apx = d.x - a.x, apy = d.y - a.y;
        const float k3 = acx * aby - acy * abx;
        const float k2 = k3 != 0 ? (apx * aby - apy * abx) / k3 : 0;
        const float k1 = abx != 0 ? (apx - k2 * acx) / abx : (aby != 0 ? (apy - k2 * acy) / aby : 0);
        d.z = a.z + k1 * (b.z - a.z) + k2 * (c.z - a.z);
        d.u = a.u + k1 * (b.u - a.u) + k2 * (c.u - a.u);
        d.v = a.v + k1 * (b.v - a.v) + k2 * (c.v - a.v);
        for (Vertex* v : {&a, &b, &c, &d}) { v->base = spriteBase_; v->offset = spriteOffset_; }
        stripOpen_ = false;
        auto& s = openStrip();
        s.vertices = {a, b, d, c};
        stripOpen_ = false;
        return;
    }
    Vertex v;
    v.x = f32(p[1]); v.y = f32(p[2]); v.z = f32(p[3]);
    const uint32_t col = (pcw_ >> 4) & 3;
    const bool tex = pcw_ & 8, vol = pcw_ & 64, small = pcw_ & 1;
    const bool packed = col == 0, floating = col == 1;
    if (!tex) {
        if (vol) v.base = packed ? p[4] : intensity(face_, f32(p[4]));
        else if (packed) v.base = p[6];
        else if (floating) v.base = argb(f32(p[4]), f32(p[5]), f32(p[6]), f32(p[7]));
        else v.base = intensity(face_, f32(p[6]));
    } else {
        if (small) uv16(v, p[4]);
        else { v.u = f32(p[5 - 1]); v.v = f32(p[5]); }
        if (vol) {
            if (packed) { v.base = p[6]; v.offset = p[7]; }
            else { v.base = intensity(face_, f32(p[6])); v.offset = intensity(faceOffset_, f32(p[7])); }
        } else if (packed) { v.base = p[6]; v.offset = p[7]; }
        else if (floating) {
            v.base = argb(f32(p[8]), f32(p[9]), f32(p[10]), f32(p[11]));
            v.offset = argb(f32(p[12]), f32(p[13]), f32(p[14]), f32(p[15]));
        } else {
            v.base = intensity(face_, f32(p[6]));
            v.offset = intensity(faceOffset_, f32(p[7]));
        }
    }
    openStrip().vertices.push_back(v);
    if (p[0] & (1u << 28)) stripOpen_ = false;
}

} // namespace ib::pvr
