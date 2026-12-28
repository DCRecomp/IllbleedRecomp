// SPDX-License-Identifier: MIT
// IB17.6: the picture between two of the game, on made-up drawings: what moves is seen at half of the way, and where
// there is a doubt the game's own picture is the one that shows. Then which picture each field of the window gets.
#include "system/machine/picture_flow.hpp"
#include "system/pvr/middle_picture.hpp"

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
float leftOf(const std::optional<DisplayList>& l, size_t strip) { return l ? l->strips[strip].vertices[0].x : -9999; }

void movement() {
    auto near = box(200, 100, 50, 0.10f, 2, 0xff204060u);
    auto after = near;
    for (auto& v : after.vertices) { v.x += 20; v.y -= 10; v.z = 0.12f; v.base = 0xff406080u; }
    const auto before = listOf({floorOf(), near}), now = listOf({floorOf(4), after});
    const auto kept = now;
    const auto m = middleOf(before, now);
    check(m && m->strips.size() == 2, "a picture between two");
    check(leftOf(m, 0) == 2 && leftOf(m, 1) == 210, "everything at half of its way");
    if (m) {
        const auto& v = m->strips[1].vertices[0];
        check(v.y == 95 && v.z > 0.109f && v.z < 0.111f && v.base == 0xff305070u, "the depth and the light too");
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
    const auto close = middleOf(listOf({floorOf(), spark(100), spark(110), spark(120)}), listOf({floorOf(4), spark(116), spark(126)}));
    check(leftOf(close, 1) == 116 && leftOf(close, 2) == 123, "a spark in doubt stays where the game has it");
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
    fields();
    if (!failures) std::cout << "middle picture ok\n";
    return failures ? 1 : 0;
}
