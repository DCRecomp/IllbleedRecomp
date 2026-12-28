// SPDX-License-Identifier: MIT
#include "middle_picture.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace ib::pvr {
namespace {
constexpr float kWidth = 640, kHeight = 480;
constexpr float kDisplay = 0.8f;    // 1/w of the game's 2D screens and display; its 3D world stays below it
constexpr float kWorldMove = 120;   // farther than this between two pictures, it is not the same movement
constexpr float kDisplayMove = 32;  // the display and the 2D screens: letters and icons do not travel, they are replaced
constexpr float kDepthRatio = 3;
constexpr double kShare = 0.6;      // of the screen's area that must be found in the picture before
constexpr size_t kWindow = 32;      // candidates looked at on each side when a piece repeats very often

uint64_t mix(uint64_t h, uint64_t v) { return (std::rotl(h, 27) ^ v) * 0x9E3779B97F4A7C15ull; }

// What stays the same in a piece while it moves: how it is drawn, its texture and the texture's place on it.
uint64_t identity(const Strip& s) {
    uint64_t h = mix(mix(0xcbf29ce484222325ull, uint64_t(s.list) << 32 | s.pcw), uint64_t(s.isp) << 32 | s.tsp);
    h = mix(h, uint64_t(s.tcw) << 32 | s.vertices.size());
    for (const auto& v : s.vertices) h = mix(h, uint64_t(std::bit_cast<uint32_t>(v.u)) << 32 | std::bit_cast<uint32_t>(v.v));
    return h ^ h >> 32;
}

float outside(float v, float size) { return v < 0 ? -v : v > size ? v - size : 0; }

// The largest move of a corner. Beside the picture the same turn of the camera moves things farther, so there a move
// counts less.
float distance(const Strip& a, const Strip& b) {
    float most = 0;
    for (size_t i = 0; i < b.vertices.size(); ++i) {
        const auto &p = a.vertices[i], &q = b.vertices[i];
        const float out = std::max(outside(q.x, kWidth), outside(q.y, kHeight));
        const float move = std::hypot(p.x - q.x, p.y - q.y) / (1 + out / 160);
        if (!(move <= most)) most = move; // also when it is not a number
        const float near = std::max(p.z, q.z), far = std::min(p.z, q.z);
        if (!(near <= far * kDepthRatio)) return INFINITY;
    }
    return most;
}

double areaOf(const Strip& s) {
    double area = 0;
    const auto x = [](const Vertex& v) { return double(std::clamp(v.x, 0.f, kWidth)); };
    const auto y = [](const Vertex& v) { return double(std::clamp(v.y, 0.f, kHeight)); };
    for (size_t i = 2; i < s.vertices.size(); ++i) {
        const auto &a = s.vertices[i - 2], &b = s.vertices[i - 1], &c = s.vertices[i];
        area += std::abs((x(b) - x(a)) * (y(c) - y(a)) - (x(c) - x(a)) * (y(b) - y(a))) / 2;
    }
    return area;
}

bool display(const Strip& s) {
    return std::all_of(s.vertices.begin(), s.vertices.end(), [](const Vertex& v) { return v.z >= kDisplay; });
}

uint32_t halfColour(uint32_t a, uint32_t b) { return (a & b) + (((a ^ b) & 0xfefefefeu) >> 1); }

struct Place {
    uint32_t x, y, z;
    bool operator==(const Place&) const = default;
};
struct PlaceHash {
    size_t operator()(const Place& p) const { return size_t(mix(mix(p.x, p.y), p.z)); }
};
Place placeOf(const Vertex& v) { return {std::bit_cast<uint32_t>(v.x), std::bit_cast<uint32_t>(v.y), std::bit_cast<uint32_t>(v.z)}; }
struct Move { float x, y, z; };
}

std::optional<DisplayList> middleOf(const DisplayList& before, const DisplayList& after, MiddleStats* result) {
    MiddleStats stats;
    struct Group { std::vector<uint32_t> before; uint32_t after = 0, seen = 0; };
    std::unordered_map<uint64_t, Group> groups;
    groups.reserve(before.strips.size());
    for (uint32_t i = 0; i < before.strips.size(); ++i) groups[identity(before.strips[i])].before.push_back(i);
    std::vector<Group*> groupOf(after.strips.size(), nullptr);
    for (size_t i = 0; i < after.strips.size(); ++i) {
        const auto it = groups.find(identity(after.strips[i]));
        if (it == groups.end()) continue;
        ++it->second.after;
        groupOf[i] = &it->second;
    }

    DisplayList out = after;
    std::unordered_map<Place, Move, PlaceHash> moves; // of the corners of the 3D world
    std::vector<uint32_t> alone;                      // pieces of the 3D world without a pair
    bool changed = false;
    for (uint32_t i = 0; i < after.strips.size(); ++i) {
        const Strip& s = after.strips[i];
        const bool flat = display(s);
        const double area = areaOf(s);
        ++stats.strips;
        stats.area += area;
        const Strip* pair = nullptr;
        float move = INFINITY;
        const float limit = flat ? kDisplayMove : kWorldMove;
        if (Group* const g = groupOf[i]) {
            const uint32_t turn = g->seen++;
            if (g->before.size() == g->after) { // as many as before: the game draws them in the same order
                pair = &before.strips[g->before[turn]];
                move = distance(*pair, s);
            } else if (!flat) { // some came or went: the nearest one, when there is no doubt
                const size_t n = g->before.size(), centre = std::min<size_t>(turn, n - 1);
                float second = INFINITY;
                for (size_t c = centre > kWindow ? centre - kWindow : 0; c < std::min(n, centre + kWindow + 1); ++c) {
                    const Strip& candidate = before.strips[g->before[c]];
                    const float d = distance(candidate, s);
                    if (d < move) { second = move; move = d; pair = &candidate; }
                    else second = std::min(second, d);
                }
                if (second < 2 * move && s.list == 2) pair = nullptr; // one of many equal particles
            }
        }
        if (!pair || !(move <= limit)) {
            if (!flat) alone.push_back(i);
            continue;
        }
        ++stats.paired;
        stats.pairedArea += area;
        stats.farthest = std::max(stats.farthest, move);
        auto& moved = out.strips[i].vertices;
        for (size_t n = 0; n < moved.size(); ++n) {
            const Vertex& a = pair->vertices[n];
            Vertex& v = moved[n];
            const Vertex b = v;
            v.x = (a.x + b.x) / 2;
            v.y = (a.y + b.y) / 2;
            v.z = (a.z + b.z) / 2;
            v.base = halfColour(a.base, b.base);
            v.offset = halfColour(a.offset, b.offset);
            changed = changed || a.x != b.x || a.y != b.y || a.z != b.z || a.base != b.base || a.offset != b.offset;
            if (!flat) moves.try_emplace(placeOf(b), Move{v.x - b.x, v.y - b.y, v.z - b.z});
        }
    }
    // A piece without a pair (the game cut it at the edge of the view, for example) goes with the corners it shares, so
    // that no hole opens beside it.
    for (const uint32_t i : alone) {
        auto& vertices = out.strips[i].vertices;
        Move sum{};
        float found = 0;
        for (const auto& v : vertices)
            if (const auto it = moves.find(placeOf(v)); it != moves.end()) {
                sum = {sum.x + it->second.x, sum.y + it->second.y, sum.z + it->second.z};
                ++found;
            }
        if (found == 0) continue;
        ++stats.joined;
        for (auto& v : vertices) {
            const auto it = moves.find(placeOf(v));
            const Move m = it != moves.end() ? it->second : Move{sum.x / found, sum.y / found, sum.z / found};
            v.x += m.x;
            v.y += m.y;
            if (v.z + m.z > 0) v.z += m.z;
        }
    }
    if (result) *result = stats;
    if (!changed || stats.share() < kShare) return std::nullopt;
    return out;
}

} // namespace ib::pvr
