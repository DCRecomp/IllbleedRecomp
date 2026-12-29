// SPDX-License-Identifier: MIT
// IB17.6: the picture between two of the game, on made-up drawings: what moves is seen at half of the way, and where
// there is a doubt the game's own picture is the one that shows. Then which picture each field of the window gets.
#include "system/machine/picture_flow.hpp"
#include "system/pvr/middle_picture.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace {
using ib::boot::PictureFlow;
using ib::pvr::DisplayList;
using ib::pvr::middleOf;
using ib::pvr::MiddleStats;
using ib::pvr::Strip;
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; }
}

constexpr float kWorld = 0.05f, kFlat = 0.95f; // 1/w of the 3D world and of the display
Strip box(float left, float top, float size, float z, uint32_t texture, uint32_t colour = 0xff808080u) {
    Strip s;
    s.tcw = texture;
    s.vertices = {{left, top, z, 0, 0, colour}, {left + size, top, z, 1, 0, colour}, {left, top + size, z, 0, 1, colour}, {left + size, top + size, z, 1, 1, colour}};
    return s;
}
Strip floorOf(float dx = 0) { return box(dx, 0, 640, kWorld, 1); } // most of the screen
DisplayList listOf(std::vector<Strip> strips) {
    DisplayList l;
    l.strips = std::move(strips);
    return l;
}
bool close(float a, float b) { return std::abs(a - b) < 0.05f; }
float leftOf(const std::optional<DisplayList>& l, size_t strip) { return l ? l->strips[strip].vertices[0].x : -9999; }

void movement() {
    auto near = box(200, 100, 50, 0.10f, 2, 0xff204060u);
    auto after = near;
    for (auto& v : after.vertices) { v.x += 20; v.y -= 10; v.z = 0.12f; v.base = 0xff406080u; }
    const auto before = listOf({floorOf(), near}), now = listOf({floorOf(4), after});
    const auto kept = now;
    const auto m = middleOf(before, now);
    check(m && m->strips.size() == 2, "a picture between two");
    check(leftOf(m, 0) == 2 && close(leftOf(m, 1), 209.09f), "everything at half of its way, as far as it is from the camera");
    if (m) {
        const auto& v = m->strips[1].vertices[0];
        check(close(v.y, 95.45f) && close(v.z * 1000, 109.09f) && v.base == 0xff305070u, "the depth and the light too");
        check(v.u == 0 && m->strips[1].vertices[3].u == 1, "the texture stays on its piece");
    }
    check(now.strips[1].vertices[0].x == kept.strips[1].vertices[0].x, "the game's own list is not touched");
    check(!middleOf(now, now), "a still picture needs none");
    check(!middleOf(DisplayList{}, now) && !middleOf(before, DisplayList{}), "nor does an empty one");
}

void doubts() {
    // A cut of the camera: the same place from the other side, or another place.
    check(!middleOf(listOf({floorOf()}), listOf({floorOf(400)})), "too far to be a movement");
    check(!middleOf(listOf({floorOf()}), listOf({box(0, 0, 640, kWorld, 7)})), "another place");
    auto far = floorOf(4);
    for (auto& v : far.vertices) v.z *= 4;
    check(!middleOf(listOf({floorOf()}), listOf({far})), "a jump in depth");
    // Something that jumps while the rest moves stays where the game has it.
    const auto m = middleOf(listOf({floorOf(), box(50, 300, 40, 0.1f, 2)}), listOf({floorOf(4), box(500, 300, 40, 0.1f, 2)}));
    check(leftOf(m, 0) == 2 && leftOf(m, 1) == 500, "a teleport is not drawn on the way");
    // The display: a letter moves with its line, but does not run from one place to another.
    const auto d = middleOf(listOf({floorOf(), box(100, 400, 16, kFlat, 3), box(300, 400, 16, kFlat, 4)}),
                            listOf({floorOf(4), box(110, 400, 16, kFlat, 3), box(350, 400, 16, kFlat, 4)}));
    check(leftOf(d, 1) == 105 && leftOf(d, 2) == 350, "the display moves a little or not at all");
    // Another number of equal letters: nobody knows which is which.
    const auto t = middleOf(listOf({floorOf(), box(100, 400, 16, kFlat, 3)}),
                            listOf({floorOf(4), box(110, 400, 16, kFlat, 3), box(130, 400, 16, kFlat, 3)}));
    check(leftOf(t, 1) == 110 && leftOf(t, 2) == 130, "letters that come and go stay in their place");
}

void particles() {
    auto spark = [](float x) { auto s = box(x, 200, 8, 0.1f, 5); s.list = 2; return s; };
    // One went out and the others are close together: the first could be two of them, the last only one.
    const auto doubt = middleOf(listOf({floorOf(), spark(100), spark(110), spark(120)}), listOf({floorOf(4), spark(116), spark(126)}));
    check(leftOf(doubt, 1) == 116 && leftOf(doubt, 2) == 123, "a spark in doubt stays where the game has it");
    const auto apart = middleOf(listOf({floorOf(), spark(100), spark(300), spark(500)}), listOf({floorOf(4), spark(304), spark(504)}));
    check(leftOf(apart, 1) == 302 && leftOf(apart, 2) == 502, "sparks without a doubt move");
}

void joined() {
    // The game cuts a wall at the edge of the view: another piece in each picture, sharing an edge with the floor.
    auto wall = box(644, 0, 100, kWorld, 9);
    wall.vertices[0] = {644, 0, kWorld, 0.25f, 0, 0xff808080u};
    wall.vertices[2] = {644, 640, kWorld, 0.25f, 1, 0xff808080u};
    MiddleStats stats;
    const auto m = middleOf(listOf({floorOf(), box(640, 0, 100, kWorld, 9)}), listOf({floorOf(4), wall}), &stats);
    check(stats.paired == 1 && stats.joined == 1, "the new piece goes with its neighbour");
    check(leftOf(m, 1) == 642 && m && m->strips[0].vertices[1].x == 642, "and leaves no hole beside it");
}

void likeness() {
    // Smoke or blood over a place that goes on: other pieces in each picture, larger together than the place itself.
    auto smoke = [](uint32_t texture, uint32_t list) { auto s = box(0, 0, 640, 0.1f, texture); s.list = list; return s; };
    const auto over = middleOf(listOf({floorOf(), smoke(20, 2), smoke(21, 2)}), listOf({floorOf(4), smoke(30, 2), smoke(31, 2)}));
    check(leftOf(over, 0) == 2 && leftOf(over, 1) == 0, "the place moves under the smoke, and the smoke stays where the game has it");
    check(!middleOf(listOf({floorOf(), smoke(20, 0), smoke(21, 0)}), listOf({floorOf(4), smoke(30, 0), smoke(31, 0)})), "but not under other walls");
    auto cut = floorOf(400);
    check(!middleOf(listOf({floorOf(), smoke(20, 2)}), listOf({cut, smoke(20, 2)})), "nor when only the smoke is the same");
    // Only smoke and a small thing: too little to tell the place by, so everything counts.
    check(!middleOf(listOf({box(100, 100, 50, kWorld, 2), smoke(20, 2)}), listOf({box(110, 100, 50, kWorld, 2), smoke(30, 2)})), "a small thing does not say it");
    // The same wall, drawn with another light or another texture: its corners are the ones of its neighbours.
    std::vector<Strip> before, after;
    for (int i = 0; i < 4; ++i) {
        before.push_back(floorOf());
        after.push_back(floorOf(4));
        before.back().tcw = after.back().tcw = 40 + i;
        if (i) after.back().tcw += 10;
    }
    MiddleStats stats;
    const auto same = middleOf(listOf(before), listOf(after), &stats);
    check(stats.paired == 1 && stats.joined == 3 && stats.share() == 1, "drawn otherwise in the same place is the same place");
    check(leftOf(same, 0) == 2 && leftOf(same, 3) == 2, "and it moves with it");
}

// A head that is shaken: pieces that hang together, the last ones farther than one thing alone may move.
void shaken() {
    const auto piece = [](float left, float right, float dx, uint32_t texture) { // `right` moves more than `left`
        auto s = box(left, 200, 40, kWorld, texture);
        s.vertices[0].x = s.vertices[2].x = left + dx;
        s.vertices[1].x = s.vertices[3].x = left + 40 + right;
        return s;
    };
    const auto before = listOf({floorOf(), piece(100, 0, 0, 2), piece(140, 0, 0, 3), piece(180, 0, 0, 4), box(400, 200, 40, kWorld, 5)});
    const auto after = listOf({floorOf(4), piece(100, 110, 90, 2), piece(140, 130, 110, 3), piece(180, 150, 130, 4), box(540, 200, 40, kWorld, 5)});
    const auto m = middleOf(before, after);
    check(close(leftOf(m, 1), 145) && close(leftOf(m, 2), 195) && close(leftOf(m, 3), 245), "a head that is shaken stays in one piece");
    check(close(leftOf(m, 4), 538), "what jumps as far by itself is where the game has it, and goes only with the place");
    // A cut to a closer view: one piece happens to be near where it was, and the whole place hangs on it.
    std::vector<Strip> far, near;
    for (int i = 0; i < 6; ++i) {
        const float x = 100.f * i, wide = 100;
        auto a = box(x, 0, wide, kWorld, 10 + i), b = a;
        a.vertices[2].y = a.vertices[3].y = b.vertices[2].y = b.vertices[3].y = 480;
        for (auto& v : b.vertices) v.x += v.x < 150 ? 100 : 200;
        far.push_back(a);
        near.push_back(b);
    }
    check(!middleOf(listOf(far), listOf(near)), "a cut to a closer view is still a cut");
}

// A real floor seen by a camera that goes back: what the game cut for the view goes with the place.
void place() {
    struct Spot { float x, far; }; // on the floor, one below the camera
    const auto piece = [](std::vector<Spot> spots, float back, uint32_t texture, float u = 0) {
        Strip s;
        s.tcw = texture;
        for (const auto& p : spots) {
            const float far = p.far + back;
            s.vertices.push_back({320 + 500 * p.x / far, 240 + 500 / far, 1 / far, u + p.x, p.far, 0xff808080u});
        }
        return s;
    };
    const auto scene = [&](float back, float u, float edge) {
        std::vector<Strip> all{box(0, 0, 640, 0.0001f, 1)};
        for (int i = 0; i < 6; ++i) {
            const float x = float(i % 3) * 3 - 4.5f, far = i < 3 ? 8.f : 11.f;
            all.push_back(piece({{x, far}, {x + 3, far}, {x, far + 3}, {x + 3, far + 3}}, back, 10 + i));
        }
        all.push_back(piece({{-1, 9}, {1, 9}, {-1, 12}, {1, 12}}, back, 30, u));                 // a shadow, cut otherwise in each picture
        all.push_back(piece({{0, edge}, {2, edge}, {0, 8 - back}, {2, 8 - back}}, back, 31, u)); // the floor under the camera
        return listOf(all);
    };
    const auto m = middleOf(scene(0, 0.5f, 1), scene(1.4f, 0.25f, -0.4f)), right = std::optional(scene(0.7f, 0, 1));
    check(m && m->strips.size() == 9, "a picture between two of a camera that goes back");
    if (!m) return;
    bool all = true;
    for (size_t n = 0; n < 4; ++n) {
        const auto &a = m->strips[7].vertices[n], &b = right->strips[7].vertices[n];
        all = all && close(a.x, b.x) && close(a.y, b.y) && close(a.z, b.z);
    }
    check(all, "the shadow lies on the floor, though the picture before has no piece like it");
    const auto& under = m->strips[8].vertices;
    bool cut = under.size() >= 4, flat = true;
    for (const auto& v : under) {
        cut = cut && v.z > 0 && v.z <= 1.0001f;
        flat = flat && std::abs(v.y - (240 + 500 * v.z)) < 0.5f; // on the same floor
    }
    check(cut, "nothing is drawn behind the camera");
    check(flat, "and the rest of the floor stays flat");
}

// Plays what the game shows in each field; gives what the window shows, "m" before a picture in between.
std::string flow(const std::vector<int>& game, bool cut = false) {
    PictureFlow f;
    std::string out;
    int shown = 0, before = 0;
    for (const int p : game) {
        if (p != shown) { before = shown; shown = p; }
        const auto s = f.field(uint64_t(p), cut ? 0 : uint64_t(before));
        out += s == PictureFlow::Show::Middle ? "m" + std::to_string(p) : std::to_string(s == PictureFlow::Show::Previous ? before : p);
        out += ' ';
    }
    return out;
}

void fields() {
    check(flow({1, 1, 2, 2, 3, 3, 4, 4}) == "1 1 m2 2 m3 3 m4 4 ", "30 pictures become 60");
    check(flow({1, 2, 3, 4, 5, 6}) == "1 2 3 4 5 6 ", "60 pictures stay as they are, with no delay");
    check(flow({1, 1, 1, 2, 2, 2}) == "1 1 1 m2 2 2 ", "20 pictures get one more each");
    check(flow({1, 1, 2, 2, 3, 3}, true) == "1 1 2 2 3 3 ", "nothing changes at a cut");
    check(flow({1, 1, 2, 3, 4, 5, 5, 6, 6}) == "1 1 m2 2 3 4 5 m6 6 ", "none is lost when the game speeds up for a moment");
    check(flow({1, 1, 2, 2, 0, 0, 5, 5, 6, 6}) == "1 1 m2 2 0 0 5 5 m6 6 ", "a film is shown as it comes");
    // At 60 again: one field late for two seconds, then the window catches up once.
    PictureFlow f;
    unsigned late = 0, caught = 0;
    f.field(1, 0);
    f.field(1, 0);
    check(f.field(2, 1) == PictureFlow::Show::Middle && f.late(), "late after a picture in between");
    for (uint64_t p = 3; p < 400; ++p) {
        const auto s = f.field(p, 0);
        if (s == PictureFlow::Show::Previous) { ++late; check(caught == 0, "the delay does not come back"); }
        else ++caught;
    }
    check(late == 119 && caught > 200, "the delay ends after two seconds");
    f.field(500, 0);
    f.field(500, 0);
    f.field(501, 500);
    f.caughtUp();
    check(f.field(502, 0) == PictureFlow::Show::Now, "no delay when the picture before is gone");
}
}

int main() {
    movement();
    doubts();
    particles();
    joined();
    likeness();
    shaken();
    place();
    fields();
    if (!failures) std::cout << "middle picture ok\n";
    return failures ? 1 : 0;
}
