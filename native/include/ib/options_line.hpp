// SPDX-License-Identifier: MIT
#pragma once
// "PC SETTINGS" line in the game's own OPTIONS screen (IB17.2). The game knows nothing about it: the line is
// added to the drawing, with the letters of the game's own texture, and the controller presses that belong to
// it are kept from the game. The game's memory, saves and recordings are the same as without the line.
#include "ib/port/port.hpp"
#include "ib/render_list.hpp"

#include <atomic>
#include <cstdint>
#include <utility>
#include <vector>

namespace ib::native {

class OptionsLine {
public:
    // The game's screen at a controller poll.
    struct Screen {
        bool open = false; // OPTIONS is waiting for the player (not PICTURE TUNING, not a fade)
        int line = 0;      // the game's selected line: 0 SOUND ... 3 PICTURE TUNING, 4 EXIT
    };
    // The same, read from the game's main memory (16 MB); closed when the memory is another size.
    static Screen screenIn(const std::vector<uint8_t>& ram);

    // The line sits between PICTURE TUNING and EXIT. What the game receives of `pad`:
    port::PadState filter(port::PadState pad, const Screen& screen);
    // A was pressed on the line since the last call.
    bool takeOpen() { return std::exchange(open_, false); }
    bool selected() const { return at_ != At::Game; }

    // How the line looks at one frame, and the same frame with the line (false and untouched when the frame is
    // not the OPTIONS screen). `glow`: 0 not selected ... 1 selected.
    struct Look {
        bool selected = false;
        float glow = 0;
    };
    Look look() const { return {selected(), glow_}; }
    static bool draw(render::RenderList& list, const Look& look);
    // Reported by the drawing: without the line on the screen, filter() passes everything to the game.
    void shown(bool now) { shown_ = now; }

private:
    // Entering: up from EXIT, the game is still moving to PICTURE TUNING. Leaving: down to EXIT, the same way.
    enum class At { Game, Line, Entering, Leaving };
    At at_ = At::Game;
    int wait_ = 0;             // polls left for the game to move
    uint16_t before_ = 0;      // directions and buttons down at the last poll (stick included)
    uint16_t kept_ = 0;        // kept from the game until released
    bool open_ = false;
    float glow_ = 0;
    std::atomic<bool> shown_{false};
};

} // namespace ib::native
