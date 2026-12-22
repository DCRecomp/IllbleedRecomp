// SPDX-License-Identifier: MIT
#pragma once
// Where the 4:3 picture goes in the window: centred with black borders, or
// stretched over the whole window ([tela] proporcao).
#include <algorithm>

namespace ib::native {

struct PictureArea {
    int x = 0, y = 0, width = 0, height = 0;
    bool operator==(const PictureArea&) const = default;
};

inline PictureArea pictureArea(int windowWidth, int windowHeight, bool stretch) {
    const int W = std::max(windowWidth, 0), H = std::max(windowHeight, 0);
    if (stretch) return {0, 0, W, H};
    int w = W, h = int(W * 3LL / 4);
    if (h > H) { h = H; w = int(H * 4LL / 3); }
    return {(W - w) / 2, (H - h) / 2, w, h};
}

} // namespace ib::native
