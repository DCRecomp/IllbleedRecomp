// SPDX-License-Identifier: MIT
#pragma once
// The 16:9 picture (IB17.3). The game sends its 3D world also beyond the sides of the 640x480 picture, so a wider
// picture shows more of the world without a change in the game: `side` more columns on each side, in the same scale.
// Only what the game draws flat over the picture needs a rule: a plain layer over the whole width (a fade, a flash)
// covers the new columns too, and a piece of the display parked outside the 4:3 picture stays hidden. Everything
// else keeps its place, so the display and the 2D screens stay in the middle.
#include "pvr_ta.hpp"

#include <cstdint>

namespace ib::pvr {

inline constexpr uint32_t kWideSide = 107; // 640 + 2 * 107 = 854 columns for 480 rows: 16:9

// The list for a picture with `side` more columns on each side, still in the coordinates of the 4:3 picture.
DisplayList widened(const DisplayList& list, uint32_t side);

} // namespace ib::pvr
