// SPDX-License-Identifier: MIT
// The software drawing gives the same pixels as the one of 0.15.2: the numbers below are from its code. The pictures are made up
// here (noise as textures, strips of every kind), with nothing of the game. Where there are two numbers, 0.15.2 itself gives the
// second one when the portable compiler builds it: the logarithm of its library rounds in another way.
#include "system/pvr/pvr_render.hpp"

#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <vector>

namespace {
struct Random {
    uint32_t s;
    uint32_t operator()() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    uint32_t below(uint32_t n) { return (*this)() % n; }
    float in(float a, float b) { return a + (b - a) * float((*this)() >> 8) / 16777216.f; }
};
struct Case { const char* name; bool textured, mip; uint32_t fog, big; uint64_t expected, portable = 0; };

uint64_t picture(const Case& c, uint32_t seed) {
    Random r{seed};
    std::vector<uint8_t> vram(8u << 20);
    for (auto& b : vram) b = uint8_t(r() >> 11);
    std::map<uint32_t, uint32_t> reg;
    reg[0x005f813c] = 19 | 14 << 16;                                         // 640x480
    reg[0x005f8088] = std::bit_cast<uint32_t>(0.0001f);                      // background: a flat colour at the start of the memory
    for (uint32_t i = 0; i < 64; ++i) vram[i] = 0;
    reg[0x005f808c] = 1u << 24;
    reg[0x005f80e4] = 16;                                                    // stride 512
    reg[0x005f8108] = r.below(4);
    reg[0x005f811c] = 0x80;
    reg[0x005f80b0] = r() & 0xffffff;
    reg[0x005f80b4] = r() & 0xffffff;
    reg[0x005f80b8] = 0xff07;
    for (uint32_t i = 0; i < 128; ++i) reg[0x005f8200 + 4 * i] = (127 - i) << 9 | (i == 127 ? 0 : 126 - i) << 1;
    for (uint32_t i = 0; i < 1024; ++i) reg[0x005f9000 + 4 * i] = r();
    ib::pvr::DisplayList list;
    static constexpr uint32_t kinds[] = {0, 0, 4, 2};
    for (uint32_t n = 0; n < (c.big ? 60u : 700u); ++n) {
        ib::pvr::Strip s;
        s.list = kinds[r.below(4)];
        s.isp = (s.list == 2 ? 6u : r.below(4) ? 6u : r.below(8)) << 29 | r.below(4) << 27 | r.below(2) << 26 | r.below(2) << 24 | r.below(2) << 23;
        s.tsp = r.below(8) << 29 | r.below(8) << 26 | (c.fog < 4 ? c.fog : r.below(4)) << 22 | r.below(4) << 19 | r.below(16) << 15 |
                r.below(2) << 13 | r.below(4) << 6;
        if (c.textured) {
            const uint32_t size = r.below(5);
            static constexpr uint32_t formats[] = {0, 1, 2, 3, 5, 6};
            s.isp |= 1u << 25;
            s.tsp |= size << 3 | (c.mip ? size : r.below(5));
            s.tcw = (c.mip ? 1u << 31 : 0) | r.below(2) << 30 | formats[r.below(6)] << 27 | (c.mip ? 0 : r.below(4) << 25) | r.below(0x100000);
        }
        const float x = r.in(-60, 640), y = r.in(-60, 480), size = c.big ? 700.f : 70.f;
        for (uint32_t v = 0, count = 3 + r.below(6); v < count; ++v) {
            ib::pvr::Vertex p;
            p.x = x + r.in(-size, size); p.y = y + r.in(-size, size); p.z = r.in(.001f, 2.f);
            p.u = r.in(-2, 3); p.v = r.in(-2, 3);
            p.base = r(); p.offset = r();
            s.vertices.push_back(p);
        }
        list.strips.push_back(s);
    }
    uint32_t w = 0, h = 0;
    const auto pixels = ib::pvr::renderSoftware(list, [&](uint32_t a) { const auto i = reg.find(a); return i == reg.end() ? 0u : i->second; }, vram, w, h);
    uint64_t hash = 0xcbf29ce484222325ull ^ w ^ uint64_t(h) << 16;
    for (const uint32_t p : pixels) hash = (hash ^ p) * 0x100000001b3ull;
    return hash;
}
} // namespace

int main() {
    static constexpr Case cases[] = {
        {"colours", false, false, 2, 0, 0x92fcb7f71a2364caull},
        {"table fog", false, false, 0, 0, 0x6a555bdc1dd40e25ull},
        {"large", false, false, 4, 1, 0x5aa99b9100eba98dull},
        {"textures", true, false, 2, 0, 0xd613f3d387684b01ull},
        {"textures and fog", true, false, 4, 0, 0xcaac18723880331bull},
        {"large textures", true, false, 4, 1, 0x7fe6325fd5b2994eull},
        {"mipmaps", true, true, 4, 0, 0x98bf34c4bb16b1b6ull, 0xbe364cbe97f5667dull},
        {"large mipmaps", true, true, 4, 1, 0x6168ce741f2c1230ull},
    };
    int failures = 0;
    for (const auto& c : cases) {
        uint64_t all = 0;
        for (uint32_t seed = 1; seed <= 4; ++seed) all = all * 31 + picture(c, seed * 0x9e3779b9u);
        const bool same = all == c.expected || (c.portable && all == c.portable);
        std::printf("%s %s 0x%016llx\n", same ? "ok  " : "FAIL", c.name, static_cast<unsigned long long>(all));
        failures += !same;
    }
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
