// SPDX-License-Identifier: MIT
// Picture enhancements of the Vulkan renderer (IB17.4), over made-up scenes: each one changes what it should and
// nothing else, and without them the picture is exactly the console's. Needs a graphics card.
#include "ib/vulkan_backend.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <set>
#include <string>

using namespace ib::native::render;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "ok      " : "FAILED  ") << what << '\n';
    failures += !ok;
}

struct Point { float x, y, w, u = 0, v = 0; }; // the world as the game's camera sees it: y down, w away
Vertex seen(const Point& p, uint32_t colour) {
    return {320 + 405 * p.x / p.w, 240 + 405 * p.y / p.w, 1 / p.w, p.u, p.v, colour, 0};
}
Vertex flat(float x, float y, float nearness, uint32_t colour) { return {x, y, nearness, 0, 0, colour, 0}; }

DrawState solid() {
    DrawState s;
    s.depthMode = 6; // nearer or equal
    return s;
}
void quad(RenderList& l, const DrawState& state, const Vertex& a, const Vertex& b, const Vertex& c, const Vertex& d) {
    const auto first = uint32_t(l.vertices.size());
    l.vertices.insert(l.vertices.end(), {a, b, c, a, c, d});
    l.draws.push_back({state, first, 6});
}
constexpr uint32_t kBack = 0xff000000, kFloor = 0xffc0c0c0, kBox = 0xffc08040;
void backdrop(RenderList& l) {
    DrawState s;
    quad(l, s, flat(0, 0, 1e-4f, kBack), flat(float(l.frame.width), 0, 1e-4f, kBack),
         flat(float(l.frame.width), float(l.frame.height), 1e-4f, kBack), flat(0, float(l.frame.height), 1e-4f, kBack));
}
// A floor 3 units under the camera and, on request, a box on it.
RenderList room(bool box) {
    RenderList l;
    backdrop(l);
    quad(l, solid(), seen({-8, 3, 6}, kFloor), seen({8, 3, 6}, kFloor), seen({8, 3, 40}, kFloor), seen({-8, 3, 40}, kFloor));
    if (box) {
        quad(l, solid(), seen({-1, 1, 12}, kBox), seen({1, 1, 12}, kBox), seen({1, 3, 12}, kBox), seen({-1, 3, 12}, kBox)); // front
        quad(l, solid(), seen({-1, 1, 12}, kBox), seen({1, 1, 12}, kBox), seen({1, 1, 14}, kBox), seen({-1, 1, 14}, kBox)); // top
    }
    return l;
}
// A 2D screen: panels one over the other, each at one depth.
RenderList panels() {
    RenderList l;
    backdrop(l);
    quad(l, solid(), flat(100, 100, .5f, kFloor), flat(500, 100, .5f, kFloor), flat(500, 400, .5f, kFloor), flat(100, 400, .5f, kFloor));
    quad(l, solid(), flat(200, 200, .52f, kBox), flat(300, 200, .52f, kBox), flat(300, 300, .52f, kBox), flat(200, 300, .52f, kBox));
    return l;
}
int light(uint32_t p) { return int((p & 255) + (p >> 8 & 255) + (p >> 16 & 255)); }

VulkanBackend card;
struct Picture { std::vector<uint32_t> native, high; };
Picture draw(const RenderList& l, const Quality& q) {
    Picture p;
    if (!card.renderHigh(l, q, p.native, p.high)) { std::cerr << "FAILED: the card did not draw\n"; std::exit(1); }
    return p;
}
uint32_t at(const std::vector<uint32_t>& p, const Vertex& v) { return p[size_t(v.y) * 640 + size_t(v.x)]; }

void testPlain() {
    for (const auto& l : {room(false), room(true)}) {
        std::vector<uint32_t> plain;
        check(card.render(l, plain), "the console's picture is drawn");
        const auto p = draw(l, {});
        check(p.native == plain && p.high.empty(), "without enhancements it is the console's picture");
        draw(l, {2, 4, 16, true}); // and again after one with everything
        check(draw(l, {}).native == plain, "also after an enhanced one");
    }
}

void testSmoothing() {
    RenderList l;
    backdrop(l);
    l.draws.push_back({solid(), uint32_t(l.vertices.size()), 3});
    for (const auto& v : {flat(100, 50, .1f, 0xffffffff), flat(500, 130, .1f, 0xffffffff), flat(180, 430, .1f, 0xffffffff)}) l.vertices.push_back(v);
    const auto shades = [&](const std::vector<uint32_t>& p) { return std::set<uint32_t>(p.begin(), p.end()).size(); };
    check(shades(draw(l, {}).native) == 2, "without it an edge has two colours");
    size_t before = 2;
    for (unsigned n = 2; n <= std::min(8u, card.maxSamples()); n *= 2) {
        const auto p = draw(l, {1, n, 1, false});
        const auto now = shades(p.native);
        check(now > before && now <= n + 1 && p.high.empty(), std::to_string(n) + " samples: " + std::to_string(now) + " colours");
        before = now;
    }
}

void testFilter() {
    // A fine board on the floor: far away the console's filter turns it to grey too early.
    auto board = std::make_shared<Texture>();
    board->width = board->height = 64;
    board->key = 0x1b17;
    for (uint32_t size = 64; size; size /= 2) {
        auto& level = board->levels.emplace_back(size_t(size) * size);
        for (uint32_t y = 0; y < size; ++y)
            for (uint32_t x = 0; x < size; ++x)
                level[size_t(y) * size + x] = size > 8 ? ((x * 8 / size) & 1 ? 0xffffffff : 0xff000000) : 0xff808080;
    }
    RenderList l;
    backdrop(l);
    l.textures.push_back(board);
    auto s = solid();
    s.textured = true;
    s.texture = 0;
    s.linear = true;
    quad(l, s, seen({-8, 3, 6, 0, 0}, ~0u), seen({8, 3, 6, 4, 0}, ~0u), seen({8, 3, 60, 4, 13}, ~0u), seen({-8, 3, 60, 0, 13}, ~0u));
    // How much neighbours along a line differ, in the distance.
    const auto contrast = [&](const Quality& q) {
        const auto p = draw(l, q).native;
        double sum = 0;
        for (int y = 270; y < 290; ++y)
            for (int x = 250; x < 390; ++x) sum += std::abs(light(p[size_t(y) * 640 + size_t(x) + 1]) - light(p[size_t(y) * 640 + size_t(x)]));
        return sum;
    };
    const double console = contrast({});
    if (card.maxAnisotropy() < 2) {
        check(contrast({1, 1, 16, false}) == console, "a card without the filter draws as the console");
        return;
    }
    const double clear = contrast({1, 1, 16, false});
    check(clear > console * 1.3, "the filter keeps the drawing of the floor: " + std::to_string(int(console)) + " to " + std::to_string(int(clear)));
    l.draws.back().state.linear = false; // the game asked for sharp texels: they stay
    check(contrast({1, 1, 16, false}) == contrast({}), "a texture without linear filter is left as it is");
}

void testContact() {
    const Quality on{1, 1, 1, true};
    const auto l = room(true);
    const auto before = draw(l, {}).native, after = draw(l, on).native;
    const auto foot = seen({0, 3, 11.8f}, 0), away = seen({-5, 3, 11.8f}, 0), front = seen({0, 1.4f, 12}, 0);
    const auto floorLight = light(at(before, foot));
    check(light(at(after, foot)) < floorLight * 95 / 100, "the floor is darker at the foot of the box: " + std::to_string(floorLight) + " to " +
                                                              std::to_string(light(at(after, foot))));
    check(light(at(after, foot)) > floorLight * 30 / 100, "and not black");
    check(at(after, away) == at(before, away), "the floor away from it is the same");
    check(light(at(after, front)) >= light(at(before, front)) * 97 / 100, "the upper part of the box too");
    size_t brighter = 0;
    for (size_t i = 0; i < before.size(); ++i) brighter += light(after[i]) > light(before[i]);
    check(!brighter, "no point gets brighter");
    const auto empty = room(false);
    check(draw(empty, {}).native == draw(empty, on).native, "a floor with nothing on it is the same");

    check(draw(panels(), {}).native == draw(panels(), on).native, "a 2D screen gets no shadow");

    // What is transparent comes after: the shadow stays under it.
    auto bar = l;
    DrawState s;
    s.list = 2;
    s.blend = true;
    s.srcFactor = 4; // by its alpha, which is whole here
    s.dstFactor = 5;
    s.useAlpha = true;
    const auto put = [&](float x, float y) { return flat(foot.x + x, foot.y + y, .9f, 0xff20e020); };
    quad(bar, s, put(-40, -10), put(40, -10), put(40, 10), put(-40, 10));
    check(at(draw(bar, on).native, foot) == at(draw(bar, {}).native, foot), "the status bar over the shadow keeps its colour");

    // Thick fog covers the shadow as it covers the floor.
    auto fog = l;
    fog.frame.fogColorTable = 0xff808080;
    fog.frame.fogDensity = 100;
    fog.frame.fogTable.fill(0xffff);
    for (auto& d : fog.draws) if (d.first) d.state.fog = 0;
    check(at(draw(fog, on).native, foot) == at(draw(fog, {}).native, foot), "nor does it come through the fog");
}

// With a larger picture the shadow has fewer points than the picture has pixels: it must be about the same shadow, and stay
// within the edges of what it is on.
void testContactLarge() {
    const auto l = room(true), empty = room(false);
    const auto foot = seen({0, 3, 11.8f}, 0), side = seen({1, 1.5f, 12}, 0);
    const auto taken = [&](const Quality& q, const Vertex& v) { // how much light the shadow takes, of a small area
        Quality off = q;
        off.contact = false;
        const auto with = draw(l, q).native, without = draw(l, off).native;
        double a = 0, b = 0;
        for (int y = -2; y <= 2; ++y)
            for (int x = -2; x <= 2; ++x) {
                const size_t i = size_t(int(v.y) + y) * 640 + size_t(int(v.x) + x);
                a += light(with[i]);
                b += light(without[i]);
            }
        return 1 - a / b;
    };
    const double console = taken({1, 1, 1, true}, foot);
    for (const Quality& q : {Quality{2, 1, 1, true}, Quality{2, 4, 16, true}, Quality{3, 4, 16, true}, Quality{4, 1, 1, true}}) {
        if (q.samples > card.maxSamples()) continue;
        const std::string name = std::to_string(q.scale) + "x with " + std::to_string(q.samples) + " samples: ";
        Quality off = q;
        off.contact = false;
        const double now = taken(q, foot);
        // Softer or stronger by up to a fifth: its points are averaged over more or less of the floor.
        check(std::abs(now - console) < console / 5, name + "the shadow at the foot is as with the console's size: " + std::to_string(console) + " and " + std::to_string(now));
        const auto with = draw(l, q).high, without = draw(l, off).high;
        size_t brighter = 0, leaked = 0;
        for (size_t i = 0; i < with.size(); ++i) brighter += light(with[i]) > light(without[i]);
        check(!brighter, name + "no point gets brighter");
        // Across the side of the box, above what the floor darkens: the floor seen beside it is far behind.
        const size_t width = size_t(640) * q.scale, row = size_t(side.y * float(q.scale)) * width, edge = size_t(side.x * float(q.scale));
        for (size_t x = edge - 40; x < edge + 40; ++x) leaked += with[row + x] != without[row + x];
        check(!leaked && with[row + edge - 40] != with[row + edge + 40], name + "nothing leaks over the edge of the box");
        check(draw(empty, q).high == draw(empty, off).high, name + "a floor with nothing on it is the same");
        check(draw(panels(), q).high == draw(panels(), off).high, name + "a 2D screen gets no shadow");
    }
}

void testOthers() {
    // A picture that the game draws to use as a texture only follows the resolution, as before.
    auto small = room(true);
    small.frame.width = small.frame.height = 256;
    const auto a = draw(small, {2, 1, 1, false}), b = draw(small, {2, 8, 16, true});
    check(a.native == b.native && a.high == b.high, "a picture for a texture gets no enhancement");
    const auto l = room(true);
    const auto all = draw(l, {2, 4, 16, true});
    check(all.high.size() == size_t(1280) * 960 && all.native.size() == size_t(640) * 480, "all together, with the large picture");
    check(all.native != draw(l, {2, 1, 1, false}).native, "and they show");
    const auto odd = draw(l, {1, 64, 64, true});
    check(odd.native.size() == size_t(640) * 480, "values above the card's are brought down");
    check(card.simplified() == 0, "the card never had to leave them out");
}
} // namespace

int main() {
    if (!card.available()) {
        std::cerr << "FAILED: no Vulkan 1.3 card\n";
        return 1;
    }
    std::cout << card.device() << ": up to " << card.maxSamples() << " samples, anisotropy " << card.maxAnisotropy() << '\n';
    testPlain();
    testSmoothing();
    testFilter();
    testContact();
    testContactLarge();
    testOthers();
    std::cout << (failures ? "FAILED\n" : "picture quality ok\n");
    return failures ? 1 : 0;
}
