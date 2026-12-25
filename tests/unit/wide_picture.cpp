// SPDX-License-Identifier: MIT
// IB17.3: the 16:9 picture on made-up drawings. What is flat over the picture follows its rules, the world shows
// beyond the sides, and the middle stays the console's picture to the last pixel.
#include "system/pvr/pvr_render.hpp"
#include "system/pvr/wide_picture.hpp"

#include <bit>
#include <cstring>
#include <iostream>
#include <map>
#include <vector>

namespace {
using ib::pvr::DisplayList;
using ib::pvr::Strip;
constexpr uint32_t kSide = ib::pvr::kWideSide, kWide = 640 + 2 * kSide;
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; }
}

Strip box(float left, float right, float top, float bottom, float z, uint32_t colour, bool textured = false) {
    Strip s;
    s.isp = (7u << 29) | (textured ? 1u << 25 : 0u); // always in front, in the order of the list
    s.tsp = 0x20800000u;
    s.vertices = {{left, top, z, 0, 0, colour}, {right, top, z, 1, 0, colour}, {left, bottom, z, 0, 1, colour}, {right, bottom, z, 1, 1, colour}};
    return s;
}
Strip triangle(float x0, float x1, float x2, float z, uint32_t colour) {
    Strip s = box(0, 0, 0, 0, z, colour);
    s.vertices = {{x0, 300, z, 0, 0, colour}, {x1, 300, z, 0, 0, colour}, {x2, 460, z, 0, 0, colour}};
    return s;
}
bool spans(const Strip& s, float left, float right) {
    return s.vertices[0].x == left && s.vertices[1].x == right && s.vertices[2].x == left && s.vertices[3].x == right;
}

void rules() {
    DisplayList l;
    l.modifierVolumes = 3;
    l.strips = {box(0, 640, 0, 480, 0.9f, 1),        // 0: a fade over the whole picture
                box(0, 639, 0, 480, 0.9f, 2),        // 1: the same, one column short as the game does
                box(0, 640, 0, 480, 0.9f, 3, true),  // 2: a 2D screen with a picture on it
                box(20, 120, 20, 60, 0.95f, 4),      // 3: a piece of the display
                box(-171, -69, 20, 60, 0.95f, 5),    // 4: one parked at the left
                box(709, 811, 20, 60, 0.95f, 6),     // 5: and at the right
                box(-20, 30, 20, 60, 0.95f, 7),      // 6: half inside
                box(0, 640, 0, 480, 0.09f, 8),       // 7: flat, but far away as the world
                box(-300, -10, 0, 480, 0.01f, 9),    // 8: the world beyond the left side
                triangle(-90, 700, 300, 0.95f, 10)}; // 9: near, but not a flat box
    const auto w = ib::pvr::widened(l, kSide);
    std::map<uint32_t, const Strip*> at;
    for (const auto& s : w.strips) at[s.vertices[0].base] = &s;
    const float left = -float(kSide), right = 640 + float(kSide);
    check(w.modifierVolumes == 3 && w.strips.size() == 8, "only the parked pieces go");
    check(!at.count(5) && !at.count(6), "a piece parked beside the picture stays hidden");
    check(spans(*at[1], left, right) && spans(*at[2], left, right), "a plain layer covers the new columns too");
    check(spans(*at[3], 0, 640), "a 2D screen keeps its place");
    check(spans(*at[4], 20, 120) && spans(*at[7], -20, 30), "the display keeps its place");
    check(spans(*at[8], 0, 640) && spans(*at[9], -300, -10), "the world keeps its place");
    check(at[10]->vertices[0].x == -90 && at[10]->vertices[1].x == 700, "a drawing that is not a flat box is not touched");
    check(w.strips.front().vertices[0].base == 1 && w.strips.back().vertices[0].base == 10, "in the same order");
}

void picture() {
    std::vector<uint8_t> vram(8u << 20);
    const auto put = [&](uint32_t at, uint32_t v) { std::memcpy(&vram[at], &v, 4); };
    // The plane behind everything: blue.
    put(0x1004, 0x20800000u);
    for (uint32_t i = 0; i < 3; ++i) {
        put(0x100c + 16 * i + 8, std::bit_cast<uint32_t>(0.5f));
        put(0x100c + 16 * i + 12, 0xff0000ffu);
    }
    std::map<uint32_t, uint32_t> regs{{0x005f808c, 0x400u | (1u << 24)}, {0x005f8088, std::bit_cast<uint32_t>(0.0001f)}, {0x005f8048, 1},
                                      {0x005f804c, 160}, {0x005f8060, 0x200000}, {0x005f8068, 639u << 16}, {0x005f806c, 479u << 16},
                                      {0x005f813c, 19u | (14u << 16)}, {0x005f8098, 1}};
    const ib::pvr::RegisterRead read = [&](uint32_t r) { const auto i = regs.find(r); return i == regs.end() ? 0u : i->second; };
    DisplayList l;
    l.strips = {box(-400, 1000, 100, 200, 0.01f, 0xff00ff00u), triangle(-90, 730, 320, 0.02f, 0xffff0000u),
                box(-171, -69, 20, 60, 0.95f, 0xffffffffu), box(40, 90, 20, 60, 0.95f, 0xffffffffu)};

    std::vector<uint32_t> plain, high, native, wide;
    const auto before = ib::pvr::renderPixels(l, read, vram, nullptr, plain, {}, &high);
    check(before.side == 0 && high.empty() && plain.size() == 640u * 480, "without the option there is only the 4:3 picture");
    const auto after = ib::pvr::renderPixels(l, read, vram, nullptr, native, {}, &wide, {}, kSide);
    check(after.side == kSide && after.width == 640 && wide.size() == size_t(kWide) * 480, "the wide picture has 854 columns");
    check(native == plain, "what goes to the video memory is the console's picture");
    if (wide.size() != size_t(kWide) * 480 || plain.size() != 640u * 480) return;
    bool same = true;
    for (size_t y = 0; y < 480; ++y) same &= !std::memcmp(&wide[y * kWide + kSide], &plain[y * 640], 640 * 4);
    check(same, "the middle of the wide picture is the 4:3 one");
    const auto px = [&](size_t x, size_t y) { return wide[y * kWide + x]; };
    const uint32_t world = plain[150 * 640 + 5], behind = plain[470 * 640 + 5], piece = plain[40 * 640 + 60];
    check(world != behind && piece != behind, "the drawing has the colours of the check");
    check(px(2, 150) == world && px(kWide - 3, 150) == world, "the world goes on at both sides");
    check(px(2, 470) == behind && px(kWide - 3, 470) == behind, "and so does the plane behind it");
    check(px(20, 40) != piece, "the parked piece is not there");
    // Negative case: without the rules the parked piece would show.
    DisplayList raw = l;
    for (auto& s : raw.strips) for (auto& v : s.vertices) v.x += float(kSide);
    std::vector<uint32_t> shown;
    ib::pvr::renderPixels(raw, read, vram, nullptr, shown);
    check(shown.size() == 640u * 480 && shown[40 * 640 + 20] == piece, "without the rules it would be");

    // Translucent surfaces that only show at the sides are ordered by their distance too.
    regs[0x005f8098] = 0;
    DisplayList order;
    order.strips = {triangle(650, 750, 700, 0.03f, 0xff00ff00u), triangle(650, 750, 700, 0.02f, 0xffff0000u)};
    for (auto& s : order.strips) s.list = 2;
    ib::pvr::renderPixels(order, read, vram, nullptr, shown, {}, &high, {}, kSide);
    check(high.size() == size_t(kWide) * 480 && high[320 * kWide + 700 + kSide] == world, "at the sides the nearer one is drawn over");
    regs[0x005f8098] = 1;

    // A picture that the game draws to use as a texture keeps its size.
    regs[0x005f8060] = 0x01000000u;
    std::vector<uint32_t> texture;
    check(ib::pvr::renderPixels(l, read, vram, nullptr, texture, {}, &high, {}, kSide).side == 0 && high.empty() && texture == plain,
          "a drawing into a texture is not widened");

    // A renderer of the card gets the same wide drawing, and its large picture is the one that is kept.
    struct Card final : ib::native::render::Backend {
        uint32_t width = 0;
        float left = 0;
        const char* name() const override { return "card"; }
        bool render(const ib::native::render::RenderList& r, std::vector<uint32_t>& p) override {
            width = r.frame.width;
            left = 1e9f;
            for (const auto& v : r.vertices) left = std::min(left, v.x);
            p.resize(size_t(width) * r.frame.height);
            for (size_t i = 0; i < p.size(); ++i) p[i] = uint32_t(i % width);
            return true;
        }
        bool renderHigh(const ib::native::render::RenderList& r, const ib::native::render::Quality& q, std::vector<uint32_t>& p, std::vector<uint32_t>& h) override {
            h.assign(size_t(r.frame.width) * r.frame.height * q.scale * q.scale, 7);
            return render(r, p);
        }
    } card;
    regs[0x005f8060] = 0x200000;
    auto stats = ib::pvr::renderPixels(l, read, vram, &card, native, {.scale = 2}, &high, {}, kSide);
    check(card.width == kWide && card.left == -400 + float(kSide), "the card draws 854 columns, moved to the middle");
    check(stats.highScale == 2 && stats.side == kSide && high.size() == size_t(kWide) * 480 * 4, "the large picture is the wide one");
    check(native.size() == 640u * 480 && native[0] == kSide && native[640 * 479 + 639] == kSide + 639, "the console gets the middle");
    stats = ib::pvr::renderPixels(l, read, vram, &card, native, {}, &high, {}, kSide);
    check(stats.highScale == 1 && high.size() == size_t(kWide) * 480 && high[1] == 1, "without the scale too");
}
} // namespace

int main() {
    rules();
    picture();
    if (!failures) std::cout << "wide picture ok\n";
    return failures ? 1 : 0;
}
