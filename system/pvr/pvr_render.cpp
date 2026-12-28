// SPDX-License-Identifier: MIT
#include "pvr_render.hpp"
#include "wide_picture.hpp"
#include "ib/texture_replacement.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <climits>
#include <cmath>
#include <thread>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>
#if defined(_M_X64) || defined(__x86_64__)
#include <emmintrin.h>
#endif

namespace ib::pvr {
namespace {
constexpr uint32_t kVramMask = (8u << 20) - 1;
constexpr uint32_t PARAM_BASE = 0x005f8020, FB_W_CTRL = 0x005f8048, FB_W_LINESTRIDE = 0x005f804c;
constexpr uint32_t FB_W_SOF1 = 0x005f8060, FB_X_CLIP = 0x005f8068, FB_Y_CLIP = 0x005f806c;
constexpr uint32_t ISP_BACKGND_D = 0x005f8088, ISP_BACKGND_T = 0x005f808c, ISP_FEED_CFG = 0x005f8098;
constexpr uint32_t FB_R_CTRL = 0x005f8044, FB_R_SOF1 = 0x005f8050, FB_R_SOF2 = 0x005f8054;
constexpr uint32_t FB_R_SIZE = 0x005f805c, SPG_CONTROL = 0x005f80d0, VO_CONTROL = 0x005f80e8;
constexpr uint32_t TEXT_CONTROL = 0x005f80e4, PAL_RAM_CTRL = 0x005f8108, PT_ALPHA_REF = 0x005f811c;
constexpr uint32_t TA_GLOB_TILE_CLIP = 0x005f813c, PALETTE = 0x005f9000, SCALER_CTL = 0x005f80f4;
constexpr uint32_t FOG_COL_RAM = 0x005f80b0, FOG_COL_VERT = 0x005f80b4, FOG_DENSITY = 0x005f80b8, FOG_TABLE = 0x005f8200;

struct Color { float r = 0, g = 0, b = 0, a = 0; };

// Snapshot of the PVR register block (0x005f8000-0x005f9fff) taken once per render.
struct RegFile {
    std::array<uint32_t, 0x800> w{};
    uint32_t operator()(uint32_t a) const {
        const uint32_t i = (a - 0x005f8000u) / 4;
        return i < w.size() ? w[i] : 0;
    }
};

uint32_t load32(const std::vector<uint8_t>& vram, uint32_t offset) {
    offset &= kVramMask & ~3u;
    return vram[offset] | vram[offset+1] << 8 | vram[offset+2] << 16 | uint32_t(vram[offset+3]) << 24;
}
// Texture memory is addressed through the 64-bit path.
uint32_t texOffset(uint32_t o) {
    o &= kVramMask;
    return ((o & ~7u) >> 1) | (o & 3u) | ((o & 4u) << 20);
}
uint8_t tex8(const std::vector<uint8_t>& vram, uint32_t o) { return vram[texOffset(o)]; }
uint16_t tex16(const std::vector<uint8_t>& vram, uint32_t o) {
    const uint32_t p = texOffset(o & ~1u);
    return uint16_t(vram[p] | vram[p+1] << 8);
}

uint32_t expand(uint32_t v, unsigned bits) { return bits == 4 ? v * 17 : (v << (8-bits)) | (v >> (2*bits-8)); }
uint32_t texel16(uint16_t t, uint32_t format) {
    switch (format) {
    case 0: return (t & 0x8000 ? 0xff000000u : 0) | expand((t>>10)&31,5) << 16 | expand((t>>5)&31,5) << 8 | expand(t&31,5);
    case 1: return 0xff000000u | expand(t>>11,5) << 16 | expand((t>>5)&63,6) << 8 | expand(t&31,5);
    case 2: return expand(t>>12,4) << 24 | expand((t>>8)&15,4) << 16 | expand((t>>4)&15,4) << 8 | expand(t&15,4);
    default: return 0xffff00ffu;
    }
}
uint32_t paletteEntry(const RegFile& reg, uint32_t index) {
    const uint32_t v = reg(PALETTE + 4 * (index & 1023));
    switch (reg(PAL_RAM_CTRL) & 3) {
    case 0: return texel16(uint16_t(v), 0);
    case 1: return texel16(uint16_t(v), 1);
    case 2: return texel16(uint16_t(v), 2);
    default: return v;
    }
}
uint32_t clampByte(int v) { return uint32_t(std::clamp(v, 0, 255)); }
uint32_t yuv(int y, int u, int v) {
    const int r = int(y + 1.375f * (v - 128)), g = int(y - 0.34375f * (u - 128) - 0.6875f * (v - 128));
    const int b = int(y + 1.71875f * (u - 128));
    return 0xff000000u | clampByte(r) << 16 | clampByte(g) << 8 | clampByte(b);
}

// Bits of a 10-bit coordinate spread to the even positions.
const std::array<uint32_t, 1024> kSpread = [] {
    std::array<uint32_t, 1024> t{};
    for (uint32_t v = 0; v < 1024; ++v)
        for (unsigned i = 0; i < 10; ++i) t[v] |= ((v >> i) & 1) << (2 * i);
    return t;
}();

uint32_t twiddle(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    const uint32_t m = std::min(w, h);
    const unsigned bits = unsigned(std::countr_zero(m));
    const uint32_t mask = m - 1;
    const uint32_t index = kSpread[y & mask & 1023] | kSpread[x & mask & 1023] << 1;
    const uint32_t block = w > h ? x >> bits : y >> bits;
    return index + (block << (2*bits));
}

// Offsets of each mipmap level (by log2 of its size) from the texture start:
// texels for the other formats, index bytes after the codebook for VQ.
constexpr uint32_t kMipPoint[11] = {0x3,0x4,0x8,0x18,0x58,0x158,0x558,0x1558,0x5558,0x15558,0x55558};
constexpr uint32_t kVqMipPoint[11] = {0x0,0x1,0x2,0x6,0x16,0x56,0x156,0x556,0x1556,0x5556,0x15556};

struct Texture {
    uint32_t address = 0, width = 8, height = 8, format = 0, stride = 0, palette = 0, start = 0;
    bool vq = false, twiddled = true, supported = true, mip = false;
    unsigned levels = 1;
};

// Level L of a mipmapped texture (0 = largest).
Texture level(const Texture& base, unsigned L) {
    Texture t = base;
    if (!base.mip) return t;
    const unsigned size = std::max(1u, base.width >> L);
    const unsigned index = unsigned(std::countr_zero(size));
    t.width = t.height = size;
    if (t.vq) {
        // The 1x1 VQ level has no index of its own; use the 2x2 level.
        const unsigned vqIndex = std::max(1u, index);
        t.width = t.height = 1u << vqIndex;
        t.address = base.start + 2048 + kVqMipPoint[vqIndex];
    } else {
        const uint32_t bpp = t.format == 5 ? 4 : t.format == 6 ? 8 : 16;
        t.address = base.start + kMipPoint[index] * bpp / 8;
    }
    return t;
}

Texture describe(uint32_t tsp, uint32_t tcw, const RegFile& reg) {
    Texture t;
    t.width = 8u << ((tsp >> 3) & 7);
    t.height = 8u << (tsp & 7);
    t.format = (tcw >> 27) & 7;
    t.vq = tcw & (1u << 30);
    t.address = (tcw & 0x1fffff) << 3;
    if (t.format == 5) t.palette = ((tcw >> 21) & 63) << 4;
    else if (t.format == 6) t.palette = ((tcw >> 25) & 3) << 8;
    else {
        t.twiddled = !(tcw & (1u << 26));
        if (!t.twiddled) {
            t.vq = false;
            t.stride = tcw & (1u << 25) ? (reg(TEXT_CONTROL) & 31) * 32 : t.width;
        }
    }
    t.start = t.address;
    t.mip = (tcw >> 31) && t.twiddled && t.width == t.height;
    if (t.mip) t.levels = unsigned(std::countr_zero(t.width)) + 1;
    if (t.vq) t.address += 2048;
    if (t.mip) t = level(t, 0);
    t.supported = t.format != 4 && t.format != 7;
    return t;
}

uint32_t fetch(const Texture& t, uint32_t x, uint32_t y, const std::vector<uint8_t>& vram,
               const RegFile& reg, uint32_t codebook) {
    if (t.vq) {
        const uint8_t index = tex8(vram, t.address + twiddle(x/2, y/2, t.width/2, t.height/2));
        const uint32_t sub = (y & 1) | ((x & 1) << 1);
        return texel16(tex16(vram, codebook + index * 8 + sub * 2), t.format);
    }
    if (t.format == 5) {
        const uint32_t i = twiddle(x, y, t.width, t.height);
        const uint8_t b = tex8(vram, t.address + i/2);
        return paletteEntry(reg, t.palette + ((i & 1) ? b >> 4 : b & 15));
    }
    if (t.format == 6) return paletteEntry(reg, t.palette + tex8(vram, t.address + twiddle(x, y, t.width, t.height)));
    if (t.format == 3) {
        const uint32_t base = t.twiddled ? twiddle(x & ~1u, y, t.width, t.height) : y * t.stride + (x & ~1u);
        const uint32_t pair = t.twiddled ? twiddle(x | 1u, y, t.width, t.height) : base + 1;
        const uint16_t a = tex16(vram, t.address + 2*base), b = tex16(vram, t.address + 2*pair);
        return yuv(x & 1 ? b >> 8 : a >> 8, a & 0xff, b & 0xff);
    }
    const uint32_t i = t.twiddled ? twiddle(x, y, t.width, t.height) : y * t.stride + x;
    return texel16(tex16(vram, t.address + 2*i), t.format);
}

// The value of each colour byte.
constexpr std::array<float, 256> kUnit = [] {
    std::array<float, 256> t{};
    for (int i = 0; i < 256; ++i) t[size_t(i)] = float(i) / 255.f;
    return t;
}();

Color unpack(uint32_t argb) {
    return {kUnit[(argb>>16)&255], kUnit[(argb>>8)&255], kUnit[argb&255], kUnit[argb>>24]};
}

struct Pixel { float u, v, z; Color base, offset; };

// size is a power of two.
int wrap(int c, uint32_t size, bool clamp, bool flip) {
    const int n = int(size);
    if (clamp) return std::clamp(c, 0, n-1);
    if (flip) {
        const int m = c & (2*n - 1);
        return m < n ? m : 2*n - 1 - m;
    }
    return c & (n - 1);
}
// int(std::floor(v)), without the call to the library.
int floorInt(float v) {
    const int i = int(v);
    return i == INT_MIN ? i : i - (float(i) > v);
}

// Draws a list of strips in rows of the picture. What does not change inside a triangle is worked out once, before the rows:
// any number of threads can then draw different rows, and every pixel sees the same order.
class Raster {
public:
    Raster(const RegFile& reg, const std::vector<uint8_t>& vram, uint32_t w, uint32_t h, Color* color, float* depth)
        : reg_(reg), vram_(vram), w_(w), h_(h), color_(color), depth_(depth),
          alphaRef_(float(reg(PT_ALPHA_REF) & 255)), fogRam_(unpack(reg(FOG_COL_RAM) | 0xff000000u)),
          fogVertex_(unpack(reg(FOG_COL_VERT) | 0xff000000u)) {
        const uint32_t d = reg(FOG_DENSITY);
        fogDensity_ = float((d >> 8) & 255) / 128.f * std::exp2(float(int8_t(d & 255)));
        for (uint32_t i = 0; i < fog_.size(); ++i) {
            const uint32_t entry = reg(FOG_TABLE + 4u * i);
            fog_[i] = {float((entry >> 8) & 255), float(entry & 255)};
        }
    }

    void add(const Strip& s, uint32_t list) {
        Surface f;
        f.isp = s.isp; f.tsp = s.tsp; f.list = list;
        if (s.isp & (1u << 25)) {
            f.levels[0] = describe(s.tsp, s.tcw, reg_);
            if (!f.levels[0].supported) return;
            const Texture base = f.levels[0];
            for (unsigned l = 0; base.mip && l < base.levels; ++l) f.levels[l] = level(base, l);
            f.codebook = (s.tcw & 0x1fffff) << 3;
        }
        const uint32_t cull = (s.isp >> 27) & 3;
        for (size_t i = 2; i < s.vertices.size(); ++i) {
            const Vertex* v[3] = {&s.vertices[i-2], &s.vertices[i-1], &s.vertices[i]};
            if (i & 1) std::swap(v[0], v[1]); // keep strip winding
            const Vertex &a = *v[0], &b = *v[1], &c = *v[2];
            Triangle t;
            t.area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
            if (t.area == 0 || (cull == 2 && t.area < 0) || (cull == 3 && t.area > 0)) continue;
            t.x0 = std::max(0, int(std::floor(std::min({a.x, b.x, c.x}))));
            t.x1 = std::min(int(w_) - 1, int(std::ceil(std::max({a.x, b.x, c.x}))));
            const int y0 = std::max(0, int(std::floor(std::min({a.y, b.y, c.y}))));
            const int y1 = std::min(int(h_) - 1, int(std::ceil(std::max({a.y, b.y, c.y}))));
            if (y0 > y1 || t.x0 > t.x1) continue;
            t.a = &a; t.b = &b; t.c = &c;
            t.ca = unpack(a.base); t.cb = unpack(b.base); t.cc = unpack(c.base);
            t.oa = unpack(a.offset); t.ob = unpack(b.offset); t.oc = unpack(c.offset);
            t.surface = uint32_t(surfaces_.size());
            rows_.push_back({y0, y1});
            triangles_.push_back(t);
        }
        surfaces_.push_back(f);
    }

    // Draws the rows [rowBegin, rowEnd) and writes them to out as RGBA8 pixels, byte order R, G, B, A.
    void draw(int rowBegin, int rowEnd, uint32_t* out) const {
        const size_t first = size_t(rowBegin) * w_, last = size_t(rowEnd) * w_;
        std::fill(color_ + first, color_ + last, Color{});
        std::fill(depth_ + first, depth_ + last, 0.f);
        for (size_t i = 0; i < triangles_.size(); ++i) {
            const int y0 = std::max(rowBegin, rows_[i].first), y1 = std::min(rowEnd - 1, rows_[i].second);
            if (y0 <= y1) triangle(triangles_[i], y0, y1);
        }
        for (size_t i = first; i < last; ++i) {
            const Color& c = color_[i];
            out[i] = uint32_t(c.r * 255.f + .5f) | uint32_t(c.g * 255.f + .5f) << 8 |
                     uint32_t(c.b * 255.f + .5f) << 16 | uint32_t(c.a * 255.f + .5f) << 24;
        }
    }

private:
    struct Surface {
        uint32_t isp = 0, tsp = 0, list = 0, codebook = 0;
        std::array<Texture, 11> levels{}; // only the first without mipmaps
    };
    struct Triangle {
        const Vertex *a, *b, *c;
        float area;
        int x0, x1;
        uint32_t surface;
        Color ca, cb, cc, oa, ob, oc;
    };

    void triangle(const Triangle& t, int y0, int y1) const {
        const Vertex &a = *t.a, &b = *t.b, &c = *t.c;
        const Surface& s = surfaces_[t.surface];
        const Texture& tex = s.levels[0];
        const float area = t.area;
        const Color &ca = t.ca, &cb = t.cb, &cc = t.cc, &oa = t.oa, &ob = t.ob, &oc = t.oc;
        const uint32_t list = s.list, fog = (s.tsp >> 22) & 3, depthMode = s.isp >> 29;
        const bool textured = s.isp & (1u << 25), offset = s.isp & (1u << 24), gouraud = s.isp & (1u << 23);
        const bool zwrite = !(s.isp & (1u << 26)) && list != 2;
        for (int y = y0; y <= y1; ++y) {
            const float py = y + 0.5f;
#if defined(_M_X64) || defined(__x86_64__)
            // The same three products for four pixels: most of the box around a triangle is outside it.
            const float side = area < 0 ? -1.f : 1.f;
            const __m128 ax = _mm_set1_ps(a.x), bx = _mm_set1_ps(b.x), cx = _mm_set1_ps(c.x), sign = _mm_set1_ps(side);
            const __m128 ay = _mm_set1_ps(a.y - py), by = _mm_set1_ps(b.y - py), cy = _mm_set1_ps(c.y - py);
            const auto outside = [&](int x) {
                const __m128 qx = _mm_add_ps(_mm_cvtepi32_ps(_mm_setr_epi32(x, x + 1, x + 2, x + 3)), _mm_set1_ps(0.5f));
                const __m128 dax = _mm_sub_ps(ax, qx), dbx = _mm_sub_ps(bx, qx), dcx = _mm_sub_ps(cx, qx);
                const __m128 e0 = _mm_mul_ps(_mm_sub_ps(_mm_mul_ps(dbx, cy), _mm_mul_ps(dcx, by)), sign);
                const __m128 e1 = _mm_mul_ps(_mm_sub_ps(_mm_mul_ps(dcx, ay), _mm_mul_ps(dax, cy)), sign);
                const __m128 e2 = _mm_mul_ps(_mm_sub_ps(_mm_mul_ps(dax, by), _mm_mul_ps(dbx, ay)), sign);
                const __m128 zero = _mm_setzero_ps();
                return _mm_movemask_ps(_mm_or_ps(_mm_or_ps(_mm_cmplt_ps(e0, zero), _mm_cmplt_ps(e1, zero)), _mm_cmplt_ps(e2, zero))) == 15;
            };
#else
            const auto outside = [](int) { return false; };
#endif
            for (int x = t.x0; x <= t.x1; ++x) {
                while (x + 3 <= t.x1 && ((x - t.x0) & 3) == 0 && outside(x)) x += 4;
                if (x > t.x1) break;
                const float px = x + 0.5f;
                float w0 = (b.x - px) * (c.y - py) - (c.x - px) * (b.y - py);
                float w1 = (c.x - px) * (a.y - py) - (a.x - px) * (c.y - py);
                float w2 = (a.x - px) * (b.y - py) - (b.x - px) * (a.y - py);
                if (area < 0) { w0 = -w0; w1 = -w1; w2 = -w2; }
                // Pixel centres on a shared edge are drawn by both triangles.
                if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                const float sum = w0 + w1 + w2;
                w0 /= sum; w1 /= sum; w2 /= sum;
                const float z = w0 * a.z + w1 * b.z + w2 * c.z;
                float& stored = depth_[size_t(y)*w_ + x];
                if (!depthPass(depthMode, z, stored)) continue;
                // Perspective-correct weights (z is 1/w).
                float p0 = w0 * a.z, p1 = w1 * b.z, p2 = w2 * c.z;
                const float ps = p0 + p1 + p2;
                if (ps != 0) { p0 /= ps; p1 /= ps; p2 /= ps; }
                Color base, off;
                if (gouraud) {
                    base = mix(ca, cb, cc, p0, p1, p2);
                    off = mix(oa, ob, oc, p0, p1, p2);
                } else { base = cc; off = oc; }
                if (!(s.tsp & (1u << 20))) base.a = 1.f;
                if (fog == 3) { base = fogRam_; base.a = fogAlpha(z); } // fog colour with table alpha
                Color out = base;
                if (textured) {
                    const float u = p0 * a.u + p1 * b.u + p2 * c.u, v = p0 * a.v + p1 * b.v + p2 * c.v;
                    float lod = 0;
                    if (tex.mip) {
                        // Level of detail from the UV change to the neighbouring pixels.
                        auto uvAt = [&](float qx, float qy, float& ou, float& ov) {
                            float q0 = ((b.x - qx) * (c.y - qy) - (c.x - qx) * (b.y - qy)) / area * a.z;
                            float q1 = ((c.x - qx) * (a.y - qy) - (a.x - qx) * (c.y - qy)) / area * b.z;
                            float q2 = ((a.x - qx) * (b.y - qy) - (b.x - qx) * (a.y - qy)) / area * c.z;
                            const float qs = q0 + q1 + q2;
                            ou = (q0 * a.u + q1 * b.u + q2 * c.u) / qs;
                            ov = (q0 * a.v + q1 * b.v + q2 * c.v) / qs;
                        };
                        float ux, vx, uy, vy;
                        uvAt(px + 1, py, ux, vx);
                        uvAt(px, py + 1, uy, vy);
                        const float sx = std::hypot((ux - u) * tex.width, (vx - v) * tex.height);
                        const float sy = std::hypot((uy - u) * tex.width, (vy - v) * tex.height);
                        lod = std::log2(std::max({sx, sy, 1e-6f})) - 1.5f; // reference sampler bias
                    }
                    Color texel = sample(s, u, v, lod);
                    if (s.tsp & (1u << 19)) texel.a = 1.f;
                    switch ((s.tsp >> 6) & 3) {
                    case 0: out = texel; break;
                    case 1: out = {texel.r*base.r, texel.g*base.g, texel.b*base.b, texel.a}; break;
                    case 2: out = {texel.r*texel.a + base.r*(1-texel.a), texel.g*texel.a + base.g*(1-texel.a), texel.b*texel.a + base.b*(1-texel.a), base.a}; break;
                    default: out = {texel.r*base.r, texel.g*base.g, texel.b*base.b, texel.a*base.a}; break;
                    }
                    if (offset) { out.r += off.r; out.g += off.g; out.b += off.b; }
                }
                out.r = std::min(out.r, 1.f); out.g = std::min(out.g, 1.f); out.b = std::min(out.b, 1.f);
                if (fog == 0) out = towards(out, fogRam_, fogAlpha(z));
                else if (fog == 1 && offset) out = towards(out, fogVertex_, off.a);
                if (list == 4 && out.a * 255.f < alphaRef_) continue;
                Color& dst = color_[size_t(y)*w_ + x];
                if (list == 2) out = blend(s.tsp, out, dst);
                dst = quantize(out);
                if (zwrite) stored = z;
            }
        }
    }

    const RegFile& reg_;
    const std::vector<uint8_t>& vram_;
    uint32_t w_, h_;
    Color* color_;
    float* depth_;
    float alphaRef_;
    Color fogRam_, fogVertex_;
    float fogDensity_ = 0;
    std::array<std::pair<float, float>, 128> fog_{};
    std::vector<Surface> surfaces_;
    std::vector<Triangle> triangles_;
    std::vector<std::pair<int, int>> rows_; // first and last of each triangle

    static Color mix(const Color& a, const Color& b, const Color& c, float p0, float p1, float p2) {
        return {a.r*p0 + b.r*p1 + c.r*p2, a.g*p0 + b.g*p1 + c.g*p2, a.b*p0 + b.b*p1 + c.b*p2, a.a*p0 + b.a*p1 + c.a*p2};
    }
    static Color towards(const Color& c, const Color& to, float k) {
        return {c.r + (to.r - c.r) * k, c.g + (to.g - c.g) * k, c.b + (to.b - c.b) * k, c.a};
    }
    // Table fog: the reference indexes FOG_TABLE by a float-like encoding of
    // FOG_DENSITY x 1/w and interpolates the two bytes of the entry.
    float fogAlpha(float z) const {
        const float v = std::clamp(fogDensity_ * z, 1.f, 255.9999f);
        const auto [e, scale] = exponent(v);
        const float m = v * 16.f / scale - 16.f;
        const float whole = float(floorInt(m));
        const int index = std::clamp(int(whole + e * 16.f), 0, 127);
        const float f = m - whole;
        const auto [near, far] = fog_[size_t(index)];
        return (near * (1 - f) + far * f) / 255.f;
    }
    // floor(log2(v)) and its power of two. The exponent of the number is the answer, except just below a power of two,
    // where the rounding of log2 can give the next one.
    static std::pair<float, float> exponent(float v) {
        const uint32_t bits = std::bit_cast<uint32_t>(v);
        if ((bits & 0x7fffff) < 0x7fff00 && v >= 1.f) return {float(int(bits >> 23) - 127), std::bit_cast<float>(bits & 0xff800000u)};
        const float e = std::floor(std::log2(v));
        return {e, std::exp2(e)};
    }
    // The nearest of the 256 values of a colour byte, halves up.
    static Color quantize(Color c) {
        auto q = [](float v) {
            v = std::clamp(v, 0.f, 1.f) * 255.f;
            if (v != v) return v;
            const int i = int(v);
            return kUnit[size_t(i + (v - float(i) >= .5f))];
        };
        return {q(c.r), q(c.g), q(c.b), q(c.a)};
    }
    static bool depthPass(uint32_t mode, float z, float stored) {
        switch (mode) {
        case 0: return false;
        case 1: return z < stored;
        case 2: return z == stored;
        case 3: return z <= stored;
        case 4: return z > stored;
        case 5: return z != stored;
        case 6: return z >= stored;
        default: return true;
        }
    }
    static Color factor(uint32_t f, const Color& src, const Color& dst, bool source) {
        const Color& other = source ? dst : src;
        switch (f) {
        case 0: return {0,0,0,0};
        case 1: return {1,1,1,1};
        case 2: return other;
        case 3: return {1-other.r, 1-other.g, 1-other.b, 1-other.a};
        case 4: return {src.a, src.a, src.a, src.a};
        case 5: return {1-src.a, 1-src.a, 1-src.a, 1-src.a};
        case 6: return {dst.a, dst.a, dst.a, dst.a};
        default: return {1-dst.a, 1-dst.a, 1-dst.a, 1-dst.a};
        }
    }
    static Color blend(uint32_t tsp, const Color& src, const Color& dst) {
        const Color sf = factor(tsp >> 29, src, dst, true), df = factor((tsp >> 26) & 7, src, dst, false);
        return {std::min(1.f, src.r*sf.r + dst.r*df.r), std::min(1.f, src.g*sf.g + dst.g*df.g),
                std::min(1.f, src.b*sf.b + dst.b*df.b), std::min(1.f, src.a*sf.a + dst.a*df.a)};
    }
    Color texel(const Texture& t, uint32_t codebook, uint32_t tsp, int x, int y) const {
        x = wrap(x, t.width, tsp & (1u << 16), tsp & (1u << 18));
        y = wrap(y, t.height, tsp & (1u << 15), tsp & (1u << 17));
        return unpack(fetch(t, uint32_t(x), uint32_t(y), vram_, reg_, codebook));
    }
    Color sampleLevel(const Texture& t, uint32_t codebook, uint32_t tsp, float u, float v, bool linear) const {
        const float fu = u * t.width, fv = v * t.height;
        if (!linear) return texel(t, codebook, tsp, floorInt(fu), floorInt(fv));
        const float su = fu - .5f, sv = fv - .5f;
        const int iu = floorInt(su), iv = floorInt(sv);
        const float du = su - iu, dv = sv - iv;
        const Color c00 = texel(t, codebook, tsp, iu, iv), c10 = texel(t, codebook, tsp, iu+1, iv);
        const Color c01 = texel(t, codebook, tsp, iu, iv+1), c11 = texel(t, codebook, tsp, iu+1, iv+1);
        return lerp(lerp(c00, c10, du), lerp(c01, c11, du), dv);
    }
    static Color lerp(const Color& p, const Color& q, float k) {
        return Color{p.r + (q.r-p.r)*k, p.g + (q.g-p.g)*k, p.b + (q.b-p.b)*k, p.a + (q.a-p.a)*k};
    }
    // Point filter: nearest texel of the nearest level. Bilinear and
    // trilinear modes: linear within and between levels, as the reference sampler.
    Color sample(const Surface& s, float u, float v, float lod) const {
        const Texture& t = s.levels[0];
        const bool linear = ((s.tsp >> 13) & 3) != 0;
        if (!t.mip) return sampleLevel(t, s.codebook, s.tsp, u, v, linear);
        lod = std::clamp(lod, 0.f, float(t.levels - 1));
        if (!linear) return sampleLevel(s.levels[unsigned(lod + .5f)], s.codebook, s.tsp, u, v, false);
        const unsigned l0 = unsigned(lod), l1 = std::min(l0 + 1, t.levels - 1);
        const Color c0 = sampleLevel(s.levels[l0], s.codebook, s.tsp, u, v, true);
        if (l1 == l0) return c0;
        return lerp(c0, sampleLevel(s.levels[l1], s.codebook, s.tsp, u, v, true), lod - float(l0));
    }
};

Strip background(const RegFile& reg, const std::vector<uint8_t>& vram) {
    const uint32_t tag = reg(ISP_BACKGND_T);
    const uint32_t base = ((reg(PARAM_BASE) & 0xf00000) + (tag & 0x1fffff) * 4) & kVramMask;
    const uint32_t skip = (tag >> 24) & 7, stride = (3 + skip) * 4;
    uint32_t ptr = base + 12 + ((tag >> 21) & 7) * stride;
    Strip s;
    s.list = 0;
    s.isp = load32(vram, base);
    s.tsp = load32(vram, base + 4);
    s.tcw = load32(vram, base + 8);
    const bool textured = s.isp & (1u << 25), small = s.isp & (1u << 22), offset = s.isp & (1u << 24);
    Vertex v[3];
    for (auto& x : v) {
        uint32_t p = ptr;
        x.x = std::bit_cast<float>(load32(vram, p)); x.y = std::bit_cast<float>(load32(vram, p+4));
        p += 12;
        if (textured) {
            if (small) { const uint32_t uv = load32(vram, p); x.u = std::bit_cast<float>(uv & 0xffff0000u); x.v = std::bit_cast<float>(uv << 16); p += 4; }
            else { x.u = std::bit_cast<float>(load32(vram, p)); x.v = std::bit_cast<float>(load32(vram, p+4)); p += 8; }
        }
        x.base = load32(vram, p); p += 4;
        if (offset) x.offset = load32(vram, p);
        ptr += stride;
    }
    const float depth = std::max(std::bit_cast<float>(reg(ISP_BACKGND_D)) - 1e-6f, 1e-11f);
    const float scale = (reg(SCALER_CTL) >> 16) & 1 ? 2.f : 1.f;
    if (!textured) {
        v[0].x = -256.f * scale; v[0].y = 0;
        v[1].x = 896.f * scale; v[1].y = 0;
        v[2].x = v[0].x; v[2].y = 480.f;
    } else {
        if (v[2].x == v[1].x) { v[2].x = v[0].x; v[2].u = v[0].u; }
        const float du = (v[1].u - v[0].u) * .4f;
        v[0].x = (v[0].x - 256.f) * scale; v[0].u -= du;
        v[1].x = (v[1].x + 256.f) * scale; v[1].u += du;
        v[2].x = (v[2].x - 256.f) * scale; v[2].u -= du;
    }
    Vertex d = v[2];
    d.x = v[1].x; d.u = v[1].u;
    for (auto* x : {&v[0], &v[1], &v[2], &d}) x->z = depth;
    s.isp = (s.isp & 0x1fffffffu) | (7u << 29);
    s.isp &= ~(3u << 27);
    s.vertices = {v[0], v[1], v[2], d};
    return s;
}
}

// Writes RGBA8 pixels (w x h) into VRAM with FB_W_CTRL, FB_W_SOF1, the line
// stride and the clip rectangle, as the reference does for the emulated framebuffer.
void writeFramebuffer(const RegFile& reg, std::vector<uint8_t>& vram, const std::vector<uint32_t>& rgba, uint32_t w, uint32_t h) {
    const uint32_t ctrl = reg(FB_W_CTRL), base = reg(FB_W_SOF1) & kVramMask;
    const uint32_t stride = (reg(FB_W_LINESTRIDE) & 0x1ff) * 8;
    const uint32_t xc = reg(FB_X_CLIP), yc = reg(FB_Y_CLIP);
    const uint32_t xmin = xc & 0x7ff, xmax = std::min((xc >> 16) & 0x7ff, w - 1);
    const uint32_t ymin = yc & 0x3ff, ymax = std::min((yc >> 16) & 0x3ff, h - 1);
    const uint32_t mode = ctrl & 7;
    const unsigned bpp = mode == 4 ? 3 : mode >= 5 ? 4 : 2;
    const uint32_t pitch = std::max(stride, w * bpp);
    const uint32_t kbit = (ctrl >> 8 & 0x80) << 8;
    // Render to texture (FB_W_SOF1 bit 24): 16-bit texels through the 64-bit
    // path with rounded channels, as the reference does for texture targets.
    const bool texture = reg(FB_W_SOF1) & 0x01000000u;
    if (texture && mode > 3) return; // only 16-bit texture targets exist
    uint8_t* const memory = vram.data();
    const uint32_t* const pixels = rgba.data();
    auto store8 = [=](uint32_t at, uint32_t v) { memory[at & kVramMask] = uint8_t(v); };
    auto store32 = [=](uint32_t at, uint32_t v) { for (unsigned i = 0; i < 4; ++i) store8(at + i, v >> (8 * i)); };
    // One loop per format and target: neither changes inside a frame.
    const auto rows = [&](auto put) {
        for (uint32_t y = ymin; y <= ymax; ++y) {
            uint32_t at = base + y * pitch + xmin * bpp;
            const uint32_t* c = pixels + size_t(y) * w;
            for (uint32_t x = xmin; x <= xmax; ++x, at += bpp) put(at, c[x] & 255, (c[x] >> 8) & 255, (c[x] >> 16) & 255, c[x] >> 24);
        }
    };
    const auto rows16 = [&](auto target) {
        static constexpr bool toTexture = decltype(target)::value;
        const auto q = [](uint32_t v, unsigned bits) {
            uint32_t o = v >> (8 - bits);
            if (toTexture && o != (0xffu >> (8 - bits))) o += (v >> (7 - bits)) & 1;
            return o;
        };
        // Linear targets whose rows do not wrap around VRAM: the vectorisable loop.
        const auto lines = [&](auto colour) {
            const uint64_t end = uint64_t(base) + uint64_t(ymax) * pitch + uint64_t(xmax + 1) * 2;
            if (toTexture || std::endian::native != std::endian::little || end > kVramMask + 1ull) return false;
            for (uint32_t y = ymin; y <= ymax; ++y) {
                uint8_t* out = memory + base + size_t(y) * pitch;
                const uint32_t* c = pixels + size_t(y) * w;
                for (uint32_t x = xmin; x <= xmax; ++x) {
                    const uint16_t v = uint16_t(colour(c[x] & 255, (c[x] >> 8) & 255, (c[x] >> 16) & 255, c[x] >> 24));
                    std::memcpy(out + size_t(x) * 2, &v, 2);
                }
            }
            return true;
        };
        const auto put16 = [=](uint32_t at, uint32_t v) {
            if (toTexture) {
                const uint32_t o = texOffset(at & ~1u);
                memory[o] = uint8_t(v);
                memory[o + 1] = uint8_t(v >> 8);
            } else { store8(at, v); store8(at + 1, v >> 8); }
        };
        const uint32_t threshold = (ctrl >> 16) & 255;
        switch (mode) {
        case 0: { const auto colour = [=](uint32_t r, uint32_t g, uint32_t b, uint32_t) { return kbit | q(r,5) << 10 | q(g,5) << 5 | q(b,5); };
                 if (!lines(colour)) rows([=](uint32_t at, uint32_t r, uint32_t g, uint32_t b, uint32_t a) { put16(at, colour(r, g, b, a)); }); break; }
        case 1: { const auto colour = [=](uint32_t r, uint32_t g, uint32_t b, uint32_t) { return q(r,5) << 11 | q(g,6) << 5 | q(b,5); };
                 if (!lines(colour)) rows([=](uint32_t at, uint32_t r, uint32_t g, uint32_t b, uint32_t a) { put16(at, colour(r, g, b, a)); }); break; }
        case 2: { const auto colour = [=](uint32_t r, uint32_t g, uint32_t b, uint32_t a) { return q(a,4) << 12 | q(r,4) << 8 | q(g,4) << 4 | q(b,4); };
                 if (!lines(colour)) rows([=](uint32_t at, uint32_t r, uint32_t g, uint32_t b, uint32_t a) { put16(at, colour(r, g, b, a)); }); break; }
        default: { const auto colour = [=](uint32_t r, uint32_t g, uint32_t b, uint32_t a) { return (a >= threshold ? 0x8000u : 0u) | q(r,5) << 10 | q(g,5) << 5 | q(b,5); };
                 if (!lines(colour)) rows([=](uint32_t at, uint32_t r, uint32_t g, uint32_t b, uint32_t a) { put16(at, colour(r, g, b, a)); }); break; }
        }
    };
    if (mode <= 3) {
        if (texture) rows16(std::true_type{});
        else rows16(std::false_type{});
    } else if (mode == 4) rows([=](uint32_t at, uint32_t r, uint32_t g, uint32_t b, uint32_t) { store8(at, b); store8(at+1, g); store8(at+2, r); });
    else if (mode == 5) rows([=](uint32_t at, uint32_t r, uint32_t g, uint32_t b, uint32_t) { store32(at, (ctrl & 0xff00) << 16 | r << 16 | g << 8 | b); });
    else rows([=](uint32_t at, uint32_t r, uint32_t g, uint32_t b, uint32_t a) { store32(at, a << 24 | r << 16 | g << 8 | b); });
}

using DrawOrder = std::vector<std::pair<const Strip*, uint32_t>>;

// The nearest depth (1/w) of the part of a strip that is inside the picture; 0 when nothing is. The console orders the
// translucent surfaces pixel by pixel, so what a strip has outside the picture must not count: a piece of ground that goes
// past the camera has a corner nearer than the status bars, thousands of pixels away from them.
float nearestInside(const Strip& s, float width, float height, float side = 0) {
    const auto inside = [&](const Vertex& v) { return v.x >= -side && v.x <= width + side && v.y >= 0 && v.y <= height; };
    float all = 0;
    bool whole = true, finite = true;
    for (const auto& v : s.vertices) {
        all = std::max(all, v.z);
        whole = whole && inside(v);
        finite = finite && std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    }
    if (whole || !finite) return all;
    struct Point { double x, y, z; };
    double nearest = 0;
    for (size_t i = 2; i < s.vertices.size(); ++i) {
        std::array<Point, 8> shape, cut; // a triangle cut by four lines has at most seven corners
        size_t n = 0;
        for (size_t k = i - 2; k <= i; ++k) shape[n++] = {s.vertices[k].x, s.vertices[k].y, s.vertices[k].z};
        const auto clip = [&](auto distance) { // keeps the side where distance >= 0
            size_t m = 0;
            for (size_t k = 0; k < n; ++k) {
                const Point &a = shape[k], &b = shape[(k + 1) % n];
                const double da = distance(a), db = distance(b);
                if (da >= 0) cut[m++] = a;
                if ((da >= 0) != (db >= 0)) {
                    const double t = da / (da - db);
                    cut[m++] = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
                }
            }
            std::swap(shape, cut);
            n = m;
        };
        clip([&](const Point& p) { return p.x + side; });
        clip([&](const Point& p) { return width + side - p.x; });
        clip([](const Point& p) { return p.y; });
        clip([&](const Point& p) { return height - p.y; });
        for (size_t k = 0; k < n; ++k) nearest = std::max(nearest, shape[k].z);
    }
    return float(nearest);
}

// Draw order: background, opaque, punch-through, then translucent (sorted
// farther first when the ISP auto-sorts; 1/w grows toward the viewer).
// side: columns added on each side of the picture. The 4:3 part keeps its own order, so the wide picture shows the same there.
DrawOrder drawOrder(const DisplayList& list, const RegFile& reg, const Strip& bg, RenderStats& stats, uint32_t side = 0) {
    DrawOrder order{{&bg, 0}};
    for (uint32_t pass : {0u, 4u})
        for (const auto& s : list.strips) if (s.list == pass) order.emplace_back(&s, pass);
    std::vector<std::pair<float, const Strip*>> translucent;
    const bool sorted = !(reg(ISP_FEED_CFG) & 1);
    for (const auto& s : list.strips) {
        if (s.list != 2) continue;
        const float width = float(stats.width), height = float(stats.height);
        float nearest = sorted ? nearestInside(s, width, height) : 0.f;
        if (sorted && side && nearest <= 0) nearest = nearestInside(s, width, height, float(side)); // only at the sides
        translucent.emplace_back(nearest, &s);
    }
    if (sorted) {
        std::stable_sort(translucent.begin(), translucent.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        stats.sortedTranslucent = uint32_t(translucent.size());
    }
    for (const auto& [depth, s] : translucent) order.emplace_back(s, 2);
    for (const auto& [strip, pass] : order) {
        for (size_t i = 2; i < strip->vertices.size(); ++i) {
            ++stats.triangles;
            const Vertex* v[3] = {&strip->vertices[i-2], &strip->vertices[i-1], &strip->vertices[i]};
            if (i & 1) std::swap(v[0], v[1]);
            const float area = (v[1]->x - v[0]->x) * (v[2]->y - v[0]->y) - (v[2]->x - v[0]->x) * (v[1]->y - v[0]->y);
            const uint32_t cull = (strip->isp >> 27) & 3;
            if (area == 0 || (cull == 2 && area < 0) || (cull == 3 && area > 0)) { ++stats.culled; continue; }
            if ((strip->isp & (1u << 25)) && !describe(strip->tsp, strip->tcw, reg).supported) { ++stats.unsupportedTextures; continue; }
            const uint32_t fog = (strip->tsp >> 22) & 3;
            if (fog == 0 || fog == 3) ++stats.fogTable;
        }
    }
    return order;
}

RegFile snapshot(const RegisterRead& read) {
    RegFile reg;
    for (uint32_t i = 0; i < reg.w.size(); ++i) reg.w[i] = read(0x005f8000u + 4 * i);
    return reg;
}

void frameSize(const RegFile& reg, RenderStats& stats) {
    const uint32_t clip = reg(TA_GLOB_TILE_CLIP);
    stats.width = ((clip & 63) + 1) * 32;
    stats.height = (((clip >> 16) & 15) + 1) * 32;
}

std::vector<uint32_t> rasterize(const DrawOrder& order, const RegFile& reg, const std::vector<uint8_t>& vram, const RenderStats& stats) {
    // Kept from one picture to the next: new memory for each one costs more than cleaning it.
    thread_local std::vector<Color> color;
    thread_local std::vector<float> depth;
    const size_t pixels = size_t(stats.width) * stats.height;
    if (color.size() < pixels) { color.resize(pixels); depth.resize(pixels); }
    Raster raster(reg, vram, stats.width, stats.height, color.data(), depth.data());
    for (const auto& [strip, pass] : order) raster.add(*strip, pass);
    std::vector<uint32_t> out(pixels);
    // Each thread takes the next rows when it ends its own: the pictures have most of the work in a part of the height.
    constexpr int kRows = 8;
    const int rows = int(stats.height);
    std::atomic<int> next = 0;
    const auto work = [&] {
        for (int begin; (begin = next.fetch_add(kRows)) < rows;) raster.draw(begin, std::min(rows, begin + kRows), out.data());
    };
    const unsigned count = std::clamp(std::thread::hardware_concurrency(), 1u, 16u);
    std::vector<std::thread> threads;
    for (unsigned b = 1; b < count; ++b) threads.emplace_back(work);
    work();
    for (auto& t : threads) t.join();
    return out;
}

// Decoded textures kept across frames, by the identity of their content.
struct TextureCache {
    struct Entry {
        std::shared_ptr<const native::render::Texture> texture;
        uint64_t lastUse = 0;
        size_t bytes = 0;
    };
    std::mutex mutex;
    std::unordered_map<uint64_t, Entry> entries;
    uint64_t frame = 0, decodes = 0;
    size_t bytes = 0;
    static constexpr size_t kBudget = 256u << 20;
    // Drops textures unused for a while, or the oldest ones over the budget.
    void trim() {
        const bool over = bytes > kBudget;
        if (!over && frame % 64) return;
        const uint64_t keep = over ? 2 : 600;
        for (auto it = entries.begin(); it != entries.end();) {
            if (frame - it->second.lastUse > keep) {
                bytes -= it->second.bytes;
                it = entries.erase(it);
            } else {
                ++it;
            }
        }
    }
};
TextureCache& textureCache() {
    static TextureCache cache;
    return cache;
}

uint64_t mix64(uint64_t h, uint64_t v) {
    h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    h *= 0xff51afd7ed558ccdull;
    return h ^ (h >> 33);
}

// Hash of texture memory [first, last) (64-bit path addresses, 8-byte
// aligned): the two 32-bit banks hold contiguous halves of the range.
uint64_t hashTextureMemory(const std::vector<uint8_t>& vram, uint32_t first, uint32_t last) {
    first &= ~7u;
    last = std::min<uint32_t>((last + 7) & ~7u, kVramMask + 1);
    if (last <= first) return 0;
    uint64_t h = 0x84222325cbf29ce4ull ^ first;
    for (const uint32_t bank : {0u, (kVramMask + 1) / 2}) {
        const uint8_t* p = vram.data() + bank + first / 2;
        const size_t n = (last - first) / 2;
        uint64_t a = h, b = ~h;
        size_t i = 0;
        for (; i + 16 <= n; i += 16) {
            uint64_t x, y;
            std::memcpy(&x, p + i, 8);
            std::memcpy(&y, p + i + 8, 8);
            a = (a ^ x) * 0x9e3779b97f4a7c15ull;
            b = (b ^ y) * 0xc2b2ae3d27d4eb4full;
            a ^= a >> 29;
            b ^= b >> 31;
        }
        for (; i < n; ++i) a = (a ^ p[i]) * 0x100000001b3ull;
        h = mix64(a, b);
    }
    return h;
}

// Everything the decoded texels depend on: the texture words, the source
// bytes (codebook and all levels), the stride register and the palette.
uint64_t textureIdentity(const Texture& base, uint32_t tsp, uint32_t tcw, const RegFile& reg,
                         const std::vector<uint8_t>& vram) {
    const uint32_t bpp = base.format == 5 ? 4 : base.format == 6 ? 8 : 16;
    uint32_t last;
    if (base.vq) last = base.address + (base.width / 2) * (base.height / 2);   // codebook, then indices
    else if (!base.twiddled) last = base.start + base.stride * base.height * 2;
    else last = base.address + base.width * base.height * bpp / 8;            // level 0 is stored last
    uint64_t h = mix64(tcw, tsp & 0x3f);
    if (!base.twiddled) h = mix64(h, reg(TEXT_CONTROL) & 31);
    h = mix64(h, hashTextureMemory(vram, base.start, last));
    if (base.format == 5 || base.format == 6) {
        h = mix64(h, reg(PAL_RAM_CTRL) & 3);
        const uint32_t count = base.format == 5 ? 16 : 256;
        for (uint32_t i = 0; i < count; ++i) h = mix64(h, reg(PALETTE + 4 * ((base.palette + i) & 1023)));
    }
    return h;
}

native::render::RenderList buildList(const DrawOrder& order, const RegFile& reg, const std::vector<uint8_t>& vram,
                                     const RenderStats& stats) {
    namespace nr = native::render;
    nr::RenderList out;
    out.frame.width = stats.width;
    out.frame.height = stats.height;
    out.frame.alphaRef = float(reg(PT_ALPHA_REF) & 255);
    out.frame.fogColorTable = (reg(FOG_COL_RAM) & 0xffffff) | 0xff000000u;
    out.frame.fogColorVertex = (reg(FOG_COL_VERT) & 0xffffff) | 0xff000000u;
    const uint32_t d = reg(FOG_DENSITY);
    out.frame.fogDensity = float((d >> 8) & 255) / 128.f * std::exp2(float(int8_t(d & 255)));
    for (uint32_t i = 0; i < 128; ++i) out.frame.fogTable[i] = uint16_t(reg(FOG_TABLE + 4 * i));
    std::map<std::pair<uint32_t, uint32_t>, int> cache;
    TextureCache& decoded = textureCache();
    std::lock_guard lock(decoded.mutex);
    ++decoded.frame;
    auto textureFor = [&](const Strip& s) {
        const auto key = std::make_pair(s.tcw, s.tsp & 0x3f);
        if (auto it = cache.find(key); it != cache.end()) return it->second;
        const Texture base = describe(s.tsp, s.tcw, reg);
        const uint64_t identity = textureIdentity(base, s.tsp, s.tcw, reg, vram);
        auto& entry = decoded.entries[identity];
        if (!entry.texture) {
            const uint32_t codebook = (s.tcw & 0x1fffff) << 3;
            auto t = std::make_shared<nr::Texture>();
            t->width = base.width;
            t->height = base.height;
            t->key = identity;
            for (unsigned l = 0; l < base.levels; ++l) {
                const Texture lv = level(base, l);
                // VQ levels smaller than 2x2 reuse the 2x2 level (the reference has no 1x1 index).
                const uint32_t w = std::max(1u, base.width >> l), h = std::max(1u, base.height >> l);
                std::vector<uint32_t> px(size_t(w) * h);
                for (uint32_t y = 0; y < h; ++y)
                    for (uint32_t x = 0; x < w; ++x)
                        px[size_t(y) * w + x] = fetch(lv, x % lv.width, y % lv.height, vram, reg, codebook);
                entry.bytes += px.size() * 4;
                t->levels.push_back(std::move(px));
            }
            decoded.bytes += entry.bytes;
            entry.texture = std::move(t);
            ++decoded.decodes;
        }
        entry.lastUse = decoded.frame;
        out.textures.push_back(entry.texture);
        return cache[key] = int(out.textures.size() - 1);
    };
    for (const auto& [strip, pass] : order) {
        const Strip& s = *strip;
        nr::DrawState st;
        st.list = uint8_t(pass);
        st.depthMode = uint8_t(s.isp >> 29);
        st.depthWrite = !(s.isp & (1u << 26)) && pass != 2;
        st.blend = pass == 2;
        st.srcFactor = uint8_t(s.tsp >> 29);
        st.dstFactor = uint8_t((s.tsp >> 26) & 7);
        st.textured = s.isp & (1u << 25);
        st.offset = s.isp & (1u << 24);
        const bool gouraud = s.isp & (1u << 23);
        st.useAlpha = s.tsp & (1u << 20);
        st.ignoreTextureAlpha = s.tsp & (1u << 19);
        st.shading = uint8_t((s.tsp >> 6) & 3);
        st.fog = uint8_t((s.tsp >> 22) & 3);
        st.linear = ((s.tsp >> 13) & 3) != 0;
        st.clampU = s.tsp & (1u << 16); st.clampV = s.tsp & (1u << 15);
        st.flipU = s.tsp & (1u << 18);  st.flipV = s.tsp & (1u << 17);
        if (st.textured) {
            if (!describe(s.tsp, s.tcw, reg).supported) continue;
            st.texture = textureFor(s);
        }
        const uint32_t cull = (s.isp >> 27) & 3;
        const uint32_t first = uint32_t(out.vertices.size());
        for (size_t i = 2; i < s.vertices.size(); ++i) {
            const Vertex* v[3] = {&s.vertices[i-2], &s.vertices[i-1], &s.vertices[i]};
            if (i & 1) std::swap(v[0], v[1]);
            const float area = (v[1]->x - v[0]->x) * (v[2]->y - v[0]->y) - (v[2]->x - v[0]->x) * (v[1]->y - v[0]->y);
            if (area == 0 || (cull == 2 && area < 0) || (cull == 3 && area > 0)) continue;
            for (int k = 0; k < 3; ++k) {
                nr::Vertex o{v[k]->x, v[k]->y, v[k]->z, v[k]->u, v[k]->v, v[k]->base, v[k]->offset};
                // Flat shading takes the colours of the last vertex.
                if (!gouraud) { o.base = v[2]->base; o.offset = v[2]->offset; }
                out.vertices.push_back(o);
            }
        }
        const uint32_t count = uint32_t(out.vertices.size()) - first;
        if (!count) continue;
        if (!out.draws.empty()) {
            auto& last = out.draws.back();
            const auto& a = last.state;
            if (last.first + last.count == first && a.list == st.list && a.depthMode == st.depthMode &&
                a.depthWrite == st.depthWrite && a.blend == st.blend && a.srcFactor == st.srcFactor &&
                a.dstFactor == st.dstFactor && a.textured == st.textured && a.offset == st.offset &&
                a.useAlpha == st.useAlpha && a.ignoreTextureAlpha == st.ignoreTextureAlpha && a.shading == st.shading &&
                a.fog == st.fog && a.linear == st.linear && a.clampU == st.clampU && a.clampV == st.clampV &&
                a.flipU == st.flipU && a.flipV == st.flipV && a.texture == st.texture) {
                last.count += count;
                continue;
            }
        }
        out.draws.push_back({st, first, count});
    }
    decoded.trim();
    return out;
}

native::render::RenderList buildRenderList(const DisplayList& list, const RegisterRead& read, const std::vector<uint8_t>& vram) {
    const RegFile reg = snapshot(read);
    RenderStats stats;
    frameSize(reg, stats);
    const Strip bg = background(reg, vram);
    return buildList(drawOrder(list, reg, bg, stats), reg, vram, stats);
}

std::vector<uint32_t> renderSoftware(const DisplayList& list, const RegisterRead& read, const std::vector<uint8_t>& vram,
                                     uint32_t& width, uint32_t& height) {
    const RegFile reg = snapshot(read);
    RenderStats stats;
    frameSize(reg, stats);
    const Strip bg = background(reg, vram);
    auto pixels = rasterize(drawOrder(list, reg, bg, stats), reg, vram, stats);
    width = stats.width;
    height = stats.height;
    return pixels;
}

RenderStats renderPixels(const DisplayList& list, const RegisterRead& read, const std::vector<uint8_t>& vram,
                         native::render::Backend* backend, std::vector<uint32_t>& pixels, const native::render::Quality& wanted,
                         std::vector<uint32_t>* high, const RenderEdit& edit, uint32_t side,
                         native::render::TextureReplacer* replacements) {
    if (high) high->clear();
    const RegFile reg = snapshot(read);
    RenderStats stats;
    stats.modifierVolumes = uint32_t(list.modifierVolumes);
    frameSize(reg, stats);
    Strip bg = background(reg, vram);
    // Only the picture of the screen gets wider, not one that the game draws to use as a texture.
    // The same for the smoothing, the filter and the contact shadow; the scale is for every picture (IB14).
    native::render::Quality quality = high ? wanted : native::render::Quality{};
    if (!high || stats.width != 640 || stats.height != 480 || (read(FB_W_SOF1) & 0x01000000u)) {
        side = 0;
        quality = {.scale = quality.scale};
    }
    DisplayList wide;
    if (side) wide = widened(list, side);
    const auto order = drawOrder(side ? wide : list, reg, bg, stats, side);
    RenderStats drawnSize = stats;
    drawnSize.width += 2 * side;
    // The picture without the scale: the one of the window is kept and its middle is the console's.
    const auto middle = [&] {
        if (!side) return;
        if (high->empty()) *high = pixels;
        for (size_t y = 0; y < stats.height; ++y)
            std::copy_n(pixels.begin() + ptrdiff_t(y * drawnSize.width + side), stats.width, pixels.begin() + ptrdiff_t(y * stats.width));
        pixels.resize(size_t(stats.width) * stats.height);
        stats.side = side;
    };
    if (backend) {
        auto commands = buildList(order, reg, vram, stats);
        if (edit) edit(commands);
        std::vector<std::shared_ptr<const native::render::Texture>> originals; // when some were replaced
        if (high && replacements && replacements->active() && stats.width == 640 && stats.height == 480 &&
            !(read(FB_W_SOF1) & 0x01000000u)) {
            const auto started = std::chrono::steady_clock::now();
            originals = commands.textures;
            if (!replacements->apply(commands)) originals.clear();
            stats.textureSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        }
        if (side) {
            commands.frame.width = drawnSize.width;
            for (auto& v : commands.vertices) v.x += float(side);
        }
        const auto draw = [&] {
            return quality.plain() ? backend->render(commands, pixels) : backend->renderHigh(commands, quality, pixels, *high);
        };
        bool drawn = draw();
        if (!drawn && !originals.empty()) { // the card has no memory for them, for example
            commands.textures = std::move(originals);
            drawn = draw();
            if (drawn) replacements->reduce();
        }
        if (!drawn && high) high->clear();
        if (drawn && pixels.size() == size_t(drawnSize.width) * stats.height) {
            stats.backend = backend->name();
            if (high && !high->empty()) stats.highScale = quality.scale;
            else if (!quality.plain()) *high = pixels; // enhanced at the console's size
            middle();
            return stats;
        }
        stats.fallbacks = 1; // the backend could not run: software renders this frame
    }
    if (side) {
        for (auto& s : wide.strips) for (auto& v : s.vertices) v.x += float(side);
        for (auto& v : bg.vertices) v.x += float(side);
    }
    pixels = rasterize(order, reg, vram, drawnSize);
    middle();
    stats.backend = "software";
    return stats;
}

void writeFrame(const RegisterRead& read, std::vector<uint8_t>& vram, const std::vector<uint32_t>& pixels,
                const RenderStats& stats) {
    writeFramebuffer(snapshot(read), vram, pixels, stats.width, stats.height);
}

bool frameWriteRange(const RegisterRead& read, const RenderStats& stats, uint32_t& first, uint32_t& last) {
    if (read(FB_W_SOF1) & 0x01000000u) return false; // texture targets are scattered by the 64-bit path
    const uint32_t ctrl = read(FB_W_CTRL), base = read(FB_W_SOF1) & kVramMask;
    const uint32_t mode = ctrl & 7;
    const unsigned bpp = mode == 4 ? 3 : mode >= 5 ? 4 : 2;
    const uint32_t pitch = std::max((read(FB_W_LINESTRIDE) & 0x1ff) * 8, stats.width * bpp);
    const uint64_t end = uint64_t(base) + uint64_t(pitch) * stats.height;
    if (end > kVramMask + 1ull) return false; // wraps around the end of VRAM
    first = base;
    last = uint32_t(end);
    return true;
}

RenderStats render(const DisplayList& list, const RegisterRead& read, std::vector<uint8_t>& vram,
                   native::render::Backend* backend) {
    std::vector<uint32_t> pixels;
    const RenderStats stats = renderPixels(list, read, vram, backend, pixels);
    writeFrame(read, vram, pixels, stats);
    return stats;
}

bool readFramebuffer(const RegisterRead& reg, const std::vector<uint8_t>& vram, bool oddField,
                     std::vector<uint32_t>& rgba, int& width, int& height) {
    const uint32_t ctrl = reg(FB_R_CTRL), size = reg(FB_R_SIZE);
    if (!(ctrl & 1) || (reg(VO_CONTROL) & 8)) return false;
    width = int((size & 0x3ff) + 1) * 2;
    height = int(((size >> 10) & 0x3ff) + 1);
    int modulus = int(((size >> 20) & 0x3ff) - 1) * 2;
    const uint32_t depth = (ctrl >> 2) & 3, concat = (ctrl >> 4) & 7;
    int bpp = 2;
    if (depth == 2) { bpp = 3; width = width * 2 / 3; modulus = modulus * 2 / 3; }
    else if (depth == 3) { bpp = 4; width /= 2; modulus /= 2; }
    uint32_t addr = reg(FB_R_SOF1);
    if (reg(SPG_CONTROL) & 0x10) {
        if (width == modulus && reg(FB_R_SOF2) == reg(FB_R_SOF1) + uint32_t(width * bpp)) { modulus = 0; height *= 2; }
        else addr = oddField ? reg(FB_R_SOF2) : reg(FB_R_SOF1);
    } else if (!((ctrl >> 23) & 1)) height = std::min(height, 240);
    rgba.resize(size_t(width) * height);
    const uint8_t* memory = vram.data();
    auto byte = [memory](uint32_t a) { return uint32_t(memory[a & kVramMask]); };
    auto pack = [](uint32_t r, uint32_t g, uint32_t b) { return r | g << 8 | b << 16 | 0xff000000u; };
    uint32_t* o = rgba.data();
    // One loop per format: the format does not change inside a frame. A 16-bit row
    // that does not wrap around VRAM is read directly, so the compiler can vectorise it.
    const auto rows16 = [&](auto colour) {
        for (int y = 0; y < height; ++y) {
            const uint32_t first = addr & kVramMask;
            if (std::endian::native == std::endian::little && first + uint32_t(width) * 2 <= kVramMask + 1) {
                const uint8_t* in = memory + first;
                for (int x = 0; x < width; ++x) {
                    uint16_t s;
                    std::memcpy(&s, in + size_t(x) * 2, 2);
                    o[x] = colour(uint32_t(s));
                }
            } else {
                for (int x = 0; x < width; ++x) {
                    const uint32_t at = addr + uint32_t(x) * 2;
                    o[x] = colour(byte(at) | byte(at + 1) << 8);
                }
            }
            o += width;
            addr += uint32_t(width) * 2 + uint32_t(modulus * bpp);
        }
    };
    const auto rows = [&](auto pixel) {
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x, addr += uint32_t(bpp)) *o++ = pixel(addr);
            addr += uint32_t(modulus * bpp);
        }
    };
    if (depth == 0) rows16([=](uint32_t s) {
        return pack(((s>>10)&31) << 3 | concat, ((s>>5)&31) << 3 | concat, (s&31) << 3 | concat);
    });
    else if (depth == 1) rows16([=](uint32_t s) {
        return pack((s>>11) << 3 | concat, ((s>>5)&63) << 2 | (concat & 3), (s&31) << 3 | concat);
    });
    else rows([&](uint32_t a) { return pack(byte(a+2), byte(a+1), byte(a)); });
    return true;
}

} // namespace ib::pvr
