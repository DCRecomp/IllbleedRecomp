// SPDX-License-Identifier: MIT
#pragma once
// Where the picture goes in the window ([tela] proporcao): a 4:3 or a 16:9 one centred with black borders, or
// stretched over the whole window. And the width of a window made for a picture of some height.
#include <algorithm>

namespace ib::native {

struct PictureArea {
    int x = 0, y = 0, width = 0, height = 0;
    bool operator==(const PictureArea&) const = default;
};

inline int pictureWidth(int height, bool wide) { return wide ? int((height * 16LL + 8) / 9) : height * 4 / 3; }

inline PictureArea pictureArea(int windowWidth, int windowHeight, bool stretch, bool wide = false) {
    const int W = std::max(windowWidth, 0), H = std::max(windowHeight, 0);
    if (stretch) return {0, 0, W, H};
    const long long across = wide ? 16 : 4, down = wide ? 9 : 3;
    int w = W, h = int(W * down / across);
    if (h > H) { h = H; w = int(H * across / down); }
    return {(W - w) / 2, (H - h) / 2, w, h};
}

} // namespace ib::native
