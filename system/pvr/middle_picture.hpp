// SPDX-License-Identifier: MIT
#pragma once
// The picture between two of the game (IB17.6). Where the game draws 30 pictures per second, one more is drawn at the
// middle of the way from each picture to the next, so that the window gets 60. It is made only from the two display
// lists: the game, its time, its sound and its memory do not take part.
#include "pvr_ta.hpp"

#include <cstdint>
#include <optional>

namespace ib::pvr {

struct MiddleStats {
    uint32_t strips = 0, paired = 0, joined = 0; // of the later list: found in the earlier one; moved with a neighbour
    double area = 0, pairedArea = 0;             // the same by the area on the screen, in square pixels
    double solid = 0, pairedSolid = 0;           // of these, what is not transparent
    float farthest = 0;                          // the largest move of a paired corner on the screen, in pixels
    // How much of the picture was in the one before. What is solid says it, where there is enough: the smoke, the blood
    // and the fades over it change in each picture.
    double share() const {
        if (solid >= 640 * 480 / 2) return pairedSolid / solid;
        return area > 0 ? pairedArea / area : 0;
    }
};

// `after` with everything that is also in `before` moved half of its way back. Nothing when both show the same, or when
// they are too different to be two moments of one movement (a cut, a teleport, another screen): then the game's own
// picture is the right one to show.
std::optional<DisplayList> middleOf(const DisplayList& before, const DisplayList& after, MiddleStats* stats = nullptr);

} // namespace ib::pvr
