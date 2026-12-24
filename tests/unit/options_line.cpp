// SPDX-License-Identifier: MIT
// IB17.2: the PC SETTINGS line of the game's OPTIONS screen, against a small model of that screen (five lines that
// wrap, one move for each press) and a drawing list made by hand with the measured places of the words.
#include "ib/options_line.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <memory>
#include <string>

using ib::native::OptionsLine;
using ib::port::PadState;
namespace render = ib::native::render;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; }
}

enum : uint16_t { kB = 2, kA = 4, kStart = 8, kUp = 0x10, kDown = 0x20, kLeft = 0x40, kRight = 0x80 };

// The game's side: it moves on a new press and answers `delay` polls later.
struct Game {
    int line = 0, tunings = 0, exits = 0, sideways = 0, delay = 2;
    uint16_t before = 0;
    std::vector<uint16_t> late;
    void poll(const PadState& pad) {
        uint16_t down = pad.buttons;
        if (pad.stickY < 0x80 - 60) down |= kUp;
        if (pad.stickY > 0x80 + 60) down |= kDown;
        late.push_back(uint16_t(down & ~before));
        before = down;
        if (int(late.size()) <= delay) return;
        const uint16_t p = late.front();
        late.erase(late.begin());
        if (p & kUp) line = (line + 4) % 5;
        if (p & kDown) line = (line + 1) % 5;
        if (p & (kLeft | kRight)) ++sideways;
        if (p & kA) line == 3 ? ++tunings : line == 4 ? ++exits : 0;
        if (p & (kB | kStart)) ++exits;
    }
};

struct Play {
    OptionsLine line;
    Game game;
    bool open = true;
    int opened = 0;
    explicit Play(bool shown = true) { line.shown(shown); }
    void poll(PadState pad) {
        game.poll(line.filter(pad, {open, game.line}));
        opened += line.takeOpen();
    }
    void press(uint16_t buttons, int held = 6, int rest = 20) {
        PadState pad;
        pad.buttons = buttons;
        for (int i = 0; i < held; ++i) poll(pad);
        for (int i = 0; i < rest; ++i) poll({});
    }
    void stick(uint8_t y) {
        PadState pad;
        pad.stickY = y;
        for (int i = 0; i < 6; ++i) poll(pad);
        for (int i = 0; i < 20; ++i) poll({});
    }
    // 0..5 as the player sees the six lines.
    int seen() const { return line.selected() ? 4 : game.line == 4 ? 5 : game.line; }
};

void testMoves() {
    for (const bool stick : {false, true}) {
        const std::string how = stick ? " (stick)" : " (buttons)";
        Play p;
        const auto down = [&] { stick ? p.stick(255) : p.press(kDown); };
        const auto up = [&] { stick ? p.stick(0) : p.press(kUp); };
        for (int i = 1; i <= 12; ++i) { down(); check(p.seen() == i % 6, "down " + std::to_string(i) + how); }
        for (int i = 11; i >= 0; --i) { up(); check(p.seen() == i % 6, "up " + std::to_string(i) + how); }
        check(!p.opened && !p.game.tunings && !p.game.exits, "moving opens nothing" + how);
    }
}

void testButtons() {
    Play p;
    for (int i = 0; i < 4; ++i) p.press(kDown);
    check(p.seen() == 4 && p.game.line == 3, "on the line the game stays on PICTURE TUNING");
    p.press(kA, 60);
    check(p.opened == 1 && !p.game.tunings, "A opens the settings once and never PICTURE TUNING");
    p.press(kLeft);
    p.press(kRight);
    check(!p.game.sideways && p.seen() == 4, "left and right do nothing on the line");
    p.press(kB);
    check(p.game.exits == 1, "B still leaves the screen");
    p.press(kStart);
    check(p.game.exits == 2, "START still leaves the screen");

    // A held button that the line kept does not reach the game when the focus moves away.
    PadState both;
    both.buttons = kA;
    for (int i = 0; i < 4; ++i) p.poll(both);
    both.buttons = kA | kUp;
    for (int i = 0; i < 4; ++i) p.poll(both);
    check(p.seen() == 3, "up leaves the line with A held");
    both.buttons = kA;
    for (int i = 0; i < 10; ++i) p.poll(both);
    check(!p.game.tunings, "the held A does not open PICTURE TUNING");
    p.press(0);
    p.press(kA);
    check(p.game.tunings == 1, "a new A opens PICTURE TUNING");
}

void testUntouched() {
    // Not on the screen, or no line drawn: every input passes as it came.
    for (const bool drawn : {true, false}) {
        Play p(drawn);
        p.open = !drawn;
        p.game.line = 3;
        for (int i = 0; i < 4096; ++i) {
            PadState pad;
            pad.buttons = uint16_t(i * 40503u >> 4);
            pad.stickX = uint8_t(i * 7);
            pad.stickY = uint8_t(i * 13);
            pad.triggerL = uint8_t(i);
            pad.triggerR = uint8_t(255 - i);
            const PadState out = p.line.filter(pad, {p.open, 3});
            if (out.buttons != pad.buttons || out.stickX != pad.stickX || out.stickY != pad.stickY || out.triggerL != pad.triggerL ||
                out.triggerR != pad.triggerR) {
                check(false, std::string("input changed ") + (drawn ? "outside the screen" : "without the line on the screen"));
                break;
            }
        }
        check(!p.line.takeOpen() && !p.line.selected(), "nothing opens there");
    }
    // The screen closes with the line selected.
    Play p;
    for (int i = 0; i < 4; ++i) p.press(kDown);
    p.open = false;
    p.press(kA);
    check(!p.line.selected() && !p.opened, "the line lets go when the screen closes");
}

void testScreen() {
    std::vector<uint8_t> ram(0x1000000);
    check(!OptionsLine::screenIn(ram).open, "another scene");
    ram[0x1a41ec] = 29;
    ram[0x16e4c6] = 3;
    check(OptionsLine::screenIn(ram).open && OptionsLine::screenIn(ram).line == 3, "waiting for the player");
    ram[0x16e4c4] = 1;
    check(!OptionsLine::screenIn(ram).open, "PICTURE TUNING is open");
    ram[0x16e4c4] = 2;
    check(!OptionsLine::screenIn(ram).open, "the screen is still opening");
    ram[0x16e4c4] = 0;
    ram[0x1a41ed] = 1;
    check(!OptionsLine::screenIn(ram).open, "a scene with the same low byte");
    check(!OptionsLine::screenIn(std::vector<uint8_t>(0x800000)).open, "memory of another size");
}

void quad(render::RenderList& l, float x, float y, float u0, float v0, float u1, float v1, uint32_t color) {
    const auto at = [&](bool r, bool b) {
        render::Vertex p;
        p.x = r ? x + u1 - u0 : x; p.y = b ? y + v1 - v0 : y; p.z = 1;
        p.u = (r ? u1 : u0) / 512; p.v = (b ? v1 : v0) / 512;
        p.base = color;
        l.vertices.push_back(p);
    };
    at(false, false); at(false, true); at(true, false);
    at(true, false); at(false, true); at(true, true);
}
render::RenderList screen(bool withTuning = true, uint32_t size = 512) {
    render::RenderList l;
    auto t = std::make_shared<render::Texture>();
    t->width = t->height = size;
    l.textures.push_back(t);
    const float rows[] = {92, 167, 239, 314, 389};
    const auto add = [&](const std::function<void()>& put) {
        render::Draw d;
        d.state.textured = true;
        d.state.texture = 0;
        d.first = uint32_t(l.vertices.size());
        put();
        d.count = uint32_t(l.vertices.size()) - d.first;
        l.draws.push_back(d);
    };
    add([&] {
        quad(l, 60, rows[0] - 38, 8, 8, 132, 84, 0xffffffff);
        if (withTuning) {
            quad(l, 57, rows[3] - 43, 200, 216, 454, 302, 0xffffffff);
            quad(l, 57, rows[3] - 43, 200, 312, 454, 398, 0xffffffff); // lit: the game's selection
        }
        quad(l, 60, rows[4] - 38, 140, 8, 240, 84, 0xffffffff);
    });
    return l;
}
bool same(const render::RenderList& a, const render::RenderList& b) {
    if (a.vertices.size() != b.vertices.size() || a.draws.size() != b.draws.size()) return false;
    for (size_t i = 0; i < a.vertices.size(); ++i) {
        const auto &p = a.vertices[i], &q = b.vertices[i];
        if (p.x != q.x || p.y != q.y || p.z != q.z || p.u != q.u || p.v != q.v || p.base != q.base || p.offset != q.offset) return false;
    }
    return true;
}

void testDrawing() {
    const auto before = screen();
    auto plain = before;
    check(OptionsLine::draw(plain, {}), "the screen is recognised");
    check(plain.draws.size() == before.draws.size() + 1, "one more drawing");
    float top = 1e9f, bottom = -1e9f, left = 1e9f, right = -1e9f;
    for (size_t i = plain.draws.back().first; i < plain.vertices.size(); ++i) {
        const auto& v = plain.vertices[i];
        top = std::min(top, v.y); bottom = std::max(bottom, v.y);
        left = std::min(left, v.x); right = std::max(right, v.x);
        check(v.u >= 0 && v.u <= 1 && v.v >= 0 && v.v <= 1, "letters inside the texture");
    }
    check(left >= 40 && right <= 360 && top >= 280 && bottom <= 390, "between PICTURE TUNING and EXIT");
    check((plain.vertices[6].y + plain.vertices[7].y) / 2 < 314 && plain.vertices[18].y > before.vertices[18].y, "the other lines make room");
    check(plain.vertices[12].base == before.vertices[12].base, "the game's selection stays lit");

    auto on = before;
    check(OptionsLine::draw(on, {true, 1}), "selected");
    check(on.draws.back().count == 2 * plain.draws.back().count, "the lit letters are added");
    check(on.vertices[12].base >> 24 == 0 && on.vertices[6].base == before.vertices[6].base, "PICTURE TUNING is no longer lit");

    // Any other frame of the game is not touched.
    for (auto other : {render::RenderList{}, screen(false), screen(true, 256)}) {
        const auto kept = other;
        check(!OptionsLine::draw(other, {true, 1}) && same(other, kept), "another frame is left as it is");
    }
    auto cut = screen();
    cut.draws[0].count += 6; // points past the end
    const auto kept = cut;
    check(!OptionsLine::draw(cut, {}) && same(cut, kept), "a list with a wrong count is left as it is");
}
} // namespace

int main() {
    testMoves();
    testButtons();
    testUntouched();
    testScreen();
    testDrawing();
    if (!failures) std::cout << "options line ok\n";
    return failures ? 1 : 0;
}
