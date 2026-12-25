// SPDX-License-Identifier: MIT
#include "ib/options_line.hpp"

#include <algorithm>
#include <cmath>

namespace ib::native {
namespace {
enum : uint16_t { kB = 0x0002, kA = 0x0004, kStart = 0x0008, kUp = 0x0010, kDown = 0x0020, kLeft = 0x0040, kRight = 0x0080 };
constexpr int kStick = 60;      // the game takes the stick for a direction from here
constexpr int kMoveWait = 12;   // polls the game has to move its own selection
constexpr float kGlowStep = 1.f / 15.f;

// The words of the OPTIONS texture (512x512, texel units). Lit copies are lower in the same texture.
constexpr float kSize = 512;
struct Cell { float x0, y0, x1, y1; };
constexpr Cell kSound{8, 8, 132, 84}, kTuning{200, 216, 454, 302}, kTuningLit{200, 312, 454, 398};
constexpr float kSoundToLit = 88, kTuningToLit = 96;
constexpr float kSoundRaise = 5; // SOUND is written this much higher in its cell

// The letters of "PC SETTINGS", as columns of those two words.
struct Letter { bool sound; float x0, x1; bool mirrored = false; };
constexpr float kGap = 17; // between the two words
constexpr Letter kPc[] = {{false, 214, 236.5f}, {false, 245.5f, 258}, {true, 24, 32, true}};
constexpr Letter kSettings[] = {{true, 24, 45}, {false, 308.5f, 322}, {false, 257.5f, 274.5f}, {false, 257.5f, 274.5f}, {false, 390.5f, 400},
                                {false, 400, 415.5f}, {false, 415.5f, 430}, {true, 32, 45}, {true, 24, 32, true}};

constexpr float kFirstRow = 74, kRowStep = 66;                 // the six lines on the screen
constexpr float kRows[] = {92, 167, 239, 314, 389};            // the game's five
constexpr float kNewRow = kFirstRow + 4 * kRowStep;
constexpr float kWordLeft = 57 - 200;                          // texture column to screen column of the words

int rowOf(float y) {
    int best = 0;
    for (int i = 1; i < 5; ++i)
        if (std::abs(kRows[i] - y) < std::abs(kRows[best] - y)) best = i;
    return best;
}
float rowTo(int row) { return kFirstRow + kRowStep * float(row == 4 ? 5 : row); }

uint32_t faded(uint32_t color, float k) {
    const auto alpha = uint32_t(std::lround(float(color >> 24) * std::clamp(k, 0.f, 1.f)));
    return alpha << 24 | (color & 0xffffff);
}
struct Box { float x0, y0, x1, y1, u0, v0, u1, v1; };
Box boxOf(const render::Vertex* v) {
    Box b{v[0].x, v[0].y, v[0].x, v[0].y, v[0].u, v[0].v, v[0].u, v[0].v};
    for (int i = 1; i < 6; ++i) {
        b.x0 = std::min(b.x0, v[i].x); b.x1 = std::max(b.x1, v[i].x);
        b.y0 = std::min(b.y0, v[i].y); b.y1 = std::max(b.y1, v[i].y);
        b.u0 = std::min(b.u0, v[i].u); b.u1 = std::max(b.u1, v[i].u);
        b.v0 = std::min(b.v0, v[i].v); b.v1 = std::max(b.v1, v[i].v);
    }
    return b;
}
bool shows(const Box& b, const Cell& c) {
    const auto near = [](float uv, float texel) { return std::abs(uv * kSize - texel) < 0.6f; };
    return near(b.u0, c.x0) && near(b.v0, c.y0) && near(b.u1, c.x1) && near(b.v1, c.y1);
}
} // namespace

OptionsLine::Screen OptionsLine::screenIn(const std::vector<uint8_t>& ram) {
    constexpr size_t kScene = 0x1a41ec, kState = 0x16e4c4; // physical addresses of the game's variables
    constexpr uint8_t kOptionsScene = 29;
    if (ram.size() != 0x1000000) return {};
    const bool here = ram[kScene] == kOptionsScene && !ram[kScene + 1] && !ram[kScene + 2] && !ram[kScene + 3];
    return {here && !ram[kState] && !ram[kState + 1], ram[kState + 2]}; // state 0: waiting for the player
}

port::PadState OptionsLine::filter(port::PadState pad, const Screen& screen) {
    uint16_t down = pad.buttons;
    if (pad.stickY < 0x80 - kStick) down |= kUp;
    if (pad.stickY > 0x80 + kStick) down |= kDown;
    const uint16_t pressed = uint16_t(down & ~before_);
    before_ = down;
    kept_ &= down;

    if (!screen.open || !shown_) at_ = At::Game;
    else switch (at_) {
    case At::Entering:
        if (screen.line == 3) at_ = At::Line;
        else if (--wait_ <= 0) at_ = At::Game;
        break;
    case At::Leaving:
        if (screen.line != 3 || --wait_ <= 0) at_ = At::Game;
        break;
    case At::Line:
        if (screen.line != 3) at_ = At::Game;
        else if (pressed & kDown) { at_ = At::Leaving; wait_ = kMoveWait; } // the game goes to EXIT
        else {
            if (pressed & kUp) at_ = At::Game; // the game is already on PICTURE TUNING
            if (pressed & kA) open_ = true;
            kept_ |= uint16_t(pressed & (kUp | kA | kLeft | kRight)); // B and Start leave the screen, as on any line
        }
        break;
    case At::Game:
        if (screen.line == 3 && (pressed & kDown) && !(pressed & (kA | kB | kStart))) {
            at_ = At::Line;
            kept_ |= kDown;
        } else if (screen.line == 4 && (pressed & kUp)) {
            at_ = At::Entering;
            wait_ = kMoveWait;
        }
        break;
    }
    glow_ = std::clamp(glow_ + (selected() ? kGlowStep : -kGlowStep), 0.f, 1.f);

    pad.buttons = uint16_t(pad.buttons & ~kept_);
    if (((kept_ & kUp) && pad.stickY < 0x80) || ((kept_ & kDown) && pad.stickY > 0x80)) pad.stickY = 0x80;
    return pad;
}

bool OptionsLine::draw(render::RenderList& list, const Look& look) {
    // The screen is known by its words: PICTURE TUNING and SOUND, drawn from one 512x512 texture.
    int words = -1;
    render::Vertex plain{};
    for (size_t d = 0; d < list.draws.size() && words < 0; ++d) {
        const auto& draw = list.draws[d];
        const int texture = draw.state.texture;
        if (!draw.state.textured || texture < 0 || draw.count % 6 || size_t(draw.first) + draw.count > list.vertices.size()) continue;
        if (list.textures[size_t(texture)]->width != kSize || list.textures[size_t(texture)]->height != kSize) continue;
        bool sound = false, tuning = false;
        for (uint32_t i = 0; i < draw.count; i += 6) {
            const auto* v = &list.vertices[draw.first + i];
            const Box b = boxOf(v);
            if (shows(b, kSound)) sound = true;
            if (shows(b, kTuning) && std::abs((b.y0 + b.y1) / 2 - kRows[3]) < 2) { tuning = true; plain = v[0]; }
        }
        if (sound && tuning) words = int(d);
    }
    if (words < 0) return false;

    for (size_t d = 0; d < list.draws.size(); ++d) {
        const auto draw = list.draws[d];
        if (!draw.state.textured || draw.count % 6 || size_t(draw.first) + draw.count > list.vertices.size()) continue;
        for (uint32_t i = 0; i < draw.count; i += 6) {
            auto* v = &list.vertices[draw.first + i];
            const Box b = boxOf(v);
            if (b.y1 - b.y0 > 300) continue; // the background pictures
            const int row = rowOf((b.y0 + b.y1) / 2);
            const float dy = rowTo(row) - kRows[row];
            const bool lit = int(d) == words && shows(b, kTuningLit), smoke = int(d) != words && row == 3 && b.x0 < 300 - 30;
            for (int k = 0; k < 6; ++k) {
                v[k].y += dy;
                if (lit && look.selected) v[k].base &= 0xffffff;       // the game's own selection is still there
                if (smoke) v[k].base = faded(v[k].base, 1 - look.glow);
            }
        }
    }

    // The new line, over everything: each letter is a piece of the game's texture.
    render::Draw added = list.draws[size_t(words)];
    added.first = uint32_t(list.vertices.size());
    const auto letters = [&](bool lit, uint32_t color) {
        float x = kTuning.x0 + 14 + kWordLeft;
        const auto piece = [&](const Letter& l) {
            const Cell& c = l.sound ? kSound : kTuning;
            const float v0 = c.y0 + (lit ? l.sound ? kSoundToLit : kTuningToLit : 0), height = c.y1 - c.y0;
            const float top = kNewRow - (kTuning.y1 - kTuning.y0) / 2 + (l.sound ? kSoundRaise : 0);
            const float u0 = l.mirrored ? l.x1 : l.x0, u1 = l.mirrored ? l.x0 : l.x1, right = x + l.x1 - l.x0;
            const auto at = [&](bool r, bool b) {
                render::Vertex p = plain;
                p.x = r ? right : x; p.y = b ? top + height : top;
                p.u = (r ? u1 : u0) / kSize; p.v = (b ? v0 + height : v0) / kSize;
                p.base = color;
                list.vertices.push_back(p);
            };
            at(false, false); at(false, true); at(true, false);
            at(true, false); at(false, true); at(true, true);
            x = right;
        };
        for (const auto& l : kPc) piece(l);
        x += kGap - 16;
        for (const auto& l : kSettings) piece(l);
    };
    letters(false, plain.base);
    if (look.selected) letters(true, plain.base);
    added.count = uint32_t(list.vertices.size()) - added.first;
    list.draws.push_back(added);
    return true;
}

} // namespace ib::native
