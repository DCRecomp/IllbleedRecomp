// SPDX-License-Identifier: MIT
#include "wide_picture.hpp"

#include <algorithm>

namespace ib::pvr {
namespace {
constexpr float kWidth = 640;
constexpr float kDisplay = 0.8f;   // 1/w of the game's 2D screens and display; its 3D world stays below it
constexpr float kEdge = 1.5f;      // the game leaves up to one column out at the right side

// The rectangle of a strip that is a flat, upright one.
struct Flat { float left, right, z; };
bool flat(const Strip& s, Flat& f) {
    if (s.vertices.size() != 4) return false;
    f = {s.vertices[0].x, s.vertices[0].x, s.vertices[0].z};
    for (const auto& v : s.vertices) {
        if (v.z != f.z) return false;
        f.left = std::min(f.left, v.x);
        f.right = std::max(f.right, v.x);
    }
    return std::all_of(s.vertices.begin(), s.vertices.end(), [&](const Vertex& v) { return v.x == f.left || v.x == f.right; });
}
}

DisplayList widened(const DisplayList& list, uint32_t side) {
    DisplayList out;
    out.modifierVolumes = list.modifierVolumes;
    out.ignored = list.ignored;
    out.strips.reserve(list.strips.size());
    for (const Strip& s : list.strips) {
        Flat f{};
        const bool layer = flat(s, f) && f.z >= kDisplay;
        if (layer && (f.right <= 0 || f.left >= kWidth)) continue; // parked beside the 4:3 picture
        out.strips.push_back(s);
        const bool textured = s.isp & (1u << 25);
        if (!layer || textured || f.left > 0 || f.right < kWidth - kEdge) continue;
        for (auto& v : out.strips.back().vertices)
            v.x = v.x == f.left ? std::min(f.left, -float(side)) : std::max(f.right, kWidth + float(side));
    }
    return out;
}

} // namespace ib::pvr
