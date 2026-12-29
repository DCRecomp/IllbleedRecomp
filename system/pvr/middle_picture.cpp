// SPDX-License-Identifier: MIT
#include "middle_picture.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace ib::pvr {
namespace {
constexpr float kWidth = 640, kHeight = 480;
constexpr float kDisplay = 0.8f;    // 1/w of the game's 2D screens and display; its 3D world stays below it
constexpr float kWorldMove = 120;   // farther than this between two pictures, it is not the same movement
constexpr float kJoinedMove = 320; // the same for a piece that hangs on another one in both pictures: a head that is shaken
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

// A corner in the space of the camera, as far as the picture tells it: 1/z is how far it is, and the other two are the place
// on the picture times that. Every movement of a solid thing is a straight map there, so what lies flat on something else at
// both ends lies flat on it at half of the way too, however the game cut the two in pieces.
struct Point {
    double x = 0, y = 0, w = 0;
    friend Point operator+(const Point& a, const Point& b) { return {a.x + b.x, a.y + b.y, a.w + b.w}; }
    friend Point operator-(const Point& a, const Point& b) { return {a.x - b.x, a.y - b.y, a.w - b.w}; }
    friend Point operator*(const Point& a, double f) { return {a.x * f, a.y * f, a.w * f}; }
};
Point pointOf(const Vertex& v) { return {(double(v.x) - 320) / v.z, (double(v.y) - 240) / v.z, 1.0 / v.z}; }

constexpr double kNear = 1;  // the nearest place that the game draws; what is nearer is cut there
constexpr double kExact = 1; // pixels: a corner went with the place

void put(Vertex& v, const Point& p) {
    v.x = float(p.x / p.w + 320);
    v.y = float(p.y / p.w + 240);
    v.z = float(1 / p.w);
}

// What of the piece is in front of the camera, with its corners at `points`, cut as the game cuts it. Each triangle becomes
// one of the same strip, joined by triangles without area.
Strip cutNear(const Strip& s, const std::vector<Point>& points) {
    Strip out = s;
    out.vertices.clear();
    struct Corner { Point at; Vertex look; };
    for (size_t i = 2; i < points.size(); ++i) {
        const size_t order[3]{i % 2 ? i - 1 : i - 2, i % 2 ? i - 2 : i - 1, i};
        std::vector<Corner> kept;
        for (int n = 0; n < 3; ++n) {
            const size_t a = order[n], b = order[(n + 1) % 3];
            const bool in = points[a].w >= kNear, next = points[b].w >= kNear;
            if (in) kept.push_back({points[a], s.vertices[a]});
            if (in == next) continue;
            const double part = (kNear - points[a].w) / (points[b].w - points[a].w);
            const auto between = [&](float p, float q) { return float(p + (q - p) * part); };
            const auto colour = [&](uint32_t p, uint32_t q) {
                uint32_t c = 0;
                for (int shift = 0; shift < 32; shift += 8)
                    c |= uint32_t(std::lround(between(float(p >> shift & 255), float(q >> shift & 255)))) << shift;
                return c;
            };
            const Vertex &p = s.vertices[a], &q = s.vertices[b];
            Corner c{points[a] + (points[b] - points[a]) * part, p};
            c.look.u = between(p.u, q.u);
            c.look.v = between(p.v, q.v);
            c.look.base = colour(p.base, q.base);
            c.look.offset = colour(p.offset, q.offset);
            kept.push_back(c);
        }
        if (kept.size() < 3) continue;
        for (auto& c : kept) put(c.look, c.at);
        if (!out.vertices.empty()) {
            out.vertices.push_back(Vertex(out.vertices.back()));
            if (out.vertices.size() % 2 == 0) out.vertices.push_back(Vertex(out.vertices.back())); // the same side to the camera
            out.vertices.push_back(kept[0].look);
        }
        out.vertices.push_back(kept[0].look);
        out.vertices.push_back(kept[1].look);
        if (kept.size() == 4) out.vertices.push_back(kept[3].look);
        out.vertices.push_back(kept[2].look);
    }
    return out;
}

// How the place itself moved from `after` back to `before`, which is how the camera moved: the one map that most corners of
// solid things agree with. A piece that the game cut at the edge of the view, another one in each picture, goes with it.
class PlaceMove {
public:
    void add(const Vertex& before, const Vertex& after, double weight) {
        if (samples_.size() < kMost) samples_.push_back({pointOf(after), pointOf(before) - pointOf(after), weight});
    }
    void solve() {
        if (samples_.size() < 12) return;
        double far = 0;
        for (const auto& s : samples_) far += 1 / s.at.w;
        scale_ = double(samples_.size()) / far;
        // Everything first, then less and less of what moves by itself.
        for (double width = 32; width >= 0.25; width /= 2)
            for (int turn = 0; turn < 2; ++turn)
                if (!fit(width)) return;
        double all = 0, with = 0;
        for (const auto& s : samples_) {
            all += s.weight;
            if (error(s.at, s.at + s.move) < kExact) with += s.weight;
        }
        found_ = with >= all / 2;
    }
    explicit operator bool() const { return found_; }
    Point before(const Point& p) const {
        const double f[4]{p.x / 320, p.y / 320, p.w, scale_};
        Point move;
        for (int i = 0; i < 4; ++i) move = move + map_[i] * f[i];
        return p + move;
    }
    // In pixels, where the picture before had it.
    double error(const Point& after, const Point& was) const {
        const Point p = before(after);
        if (p.w <= 0 || was.w <= 0) return INFINITY;
        return std::hypot(p.x / p.w - was.x / was.w, p.y / p.w - was.y / was.w);
    }

private:
    static constexpr size_t kMost = 20000;
    struct Sample { Point at, move; double weight; };
    bool fit(double width) {
        double m[4][7]{};
        for (const auto& s : samples_) {
            const double e = error(s.at, s.at + s.move) / width, near = 1 / s.at.w;
            const double weight = started_ ? s.weight / ((1 + e * e) * (1 + e * e)) : s.weight;
            if (!(weight > 0)) continue;
            const double f[4]{s.at.x * near / 320, s.at.y * near / 320, 1, near * scale_};
            const double to[3]{s.move.x * near, s.move.y * near, s.move.w * near};
            for (int i = 0; i < 4; ++i) {
                for (int j = 0; j < 4; ++j) m[i][j] += weight * f[i] * f[j];
                for (int j = 0; j < 3; ++j) m[i][4 + j] += weight * f[i] * to[j];
            }
        }
        started_ = true;
        const double least = 1e-9 * (m[0][0] + m[1][1] + m[2][2] + m[3][3]);
        if (!(least > 0)) return false;
        for (int i = 0; i < 4; ++i) m[i][i] += least; // where nothing tells the movement, there is none
        for (int i = 0; i < 4; ++i)
            for (int r = 0; r < 4; ++r) {
                if (r == i) continue;
                const double k = m[r][i] / m[i][i];
                for (int c = i; c < 7; ++c) m[r][c] -= k * m[i][c];
            }
        for (int i = 0; i < 4; ++i) map_[i] = {m[i][4] / m[i][i], m[i][5] / m[i][i], m[i][6] / m[i][i]};
        return true;
    }
    std::vector<Sample> samples_;
    std::array<Point, 4> map_{};
    double scale_ = 1;
    bool started_ = false, found_ = false;
};
} // namespace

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
    struct Corner { Point move; Vertex middle; };
    std::unordered_map<Place, Corner, PlaceHash> corners; // of the 3D world, already moved
    PlaceMove place;
    struct Pair { uint32_t after; const Strip* before; double area; float move; bool flat; };
    std::vector<Pair> found, fast;
    std::vector<uint32_t> alone;                      // pieces of the 3D world without a pair
    bool changed = false;
    for (uint32_t i = 0; i < after.strips.size(); ++i) {
        const Strip& s = after.strips[i];
        const bool flat = display(s);
        const double area = areaOf(s);
        ++stats.strips;
        stats.area += area;
        if (s.list == 0) stats.solid += area;
        const Strip* pair = nullptr;
        float move = INFINITY;
        const float limit = flat ? kDisplayMove : kWorldMove;
        if (Group* const g = groupOf[i]) {
            const uint32_t turn = g->seen++;
            if (g->before.size() == g->after) { // as many as before: the game draws them in the same order
                pair = &before.strips[g->before[turn]];
                move = distance(*pair, s);
            }
            if (!flat && !(move <= limit)) { // some came or went: the nearest one, when there is no doubt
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
            if (!flat && pair && move <= kJoinedMove) fast.push_back({i, pair, area, move, flat});
            else if (!flat) alone.push_back(i);
            continue;
        }
        found.push_back({i, pair, area, move, flat});
    }
    // A thing that moves fast: some of its pieces pass the limit and others do not, and half of a head would stay behind. The
    // ones that hang on a piece that was found, at the same corner in both pictures, are of the same thing.
    if (!fast.empty()) {
        std::unordered_map<Place, Place, PlaceHash> joints; // where a corner is, and where it was
        const auto join = [&](const Strip& was, const Strip& is) {
            for (size_t n = 0; n < is.vertices.size(); ++n) joints.try_emplace(placeOf(is.vertices[n]), placeOf(was.vertices[n]));
        };
        for (const auto& p : found)
            if (!p.flat) join(*p.before, after.strips[p.after]);
        for (bool more = true; more;) {
            more = false;
            for (auto& p : fast) {
                if (!p.before) continue;
                const Strip& s = after.strips[p.after];
                size_t same = 0;
                for (size_t n = 0; n < s.vertices.size(); ++n) {
                    const auto it = joints.find(placeOf(s.vertices[n]));
                    same += it != joints.end() && it->second == placeOf(p.before->vertices[n]);
                }
                if (!same) continue;
                join(*p.before, s);
                found.push_back(p);
                p.before = nullptr;
                more = true;
            }
        }
        for (const auto& p : fast)
            if (p.before) alone.push_back(p.after);
        std::sort(alone.begin(), alone.end());
    }
    for (const auto& [i, pair, area, move, flat] : found) {
        ++stats.paired;
        stats.farthest = std::max(stats.farthest, move);
        if (flat || move <= kWorldMove) { // the others do not say that it is the same place: a cut to a closer view has them too
            stats.pairedArea += area;
            if (after.strips[i].list == 0) stats.pairedSolid += area;
        }
        const Strip& s = after.strips[i];
        auto& moved = out.strips[i].vertices;
        for (size_t n = 0; n < moved.size(); ++n) {
            const Vertex& a = pair->vertices[n];
            Vertex& v = moved[n];
            const Vertex b = v;
            const bool solid = !flat && a.z > 0 && b.z > 0;
            if (solid) {
                put(v, (pointOf(a) + pointOf(b)) * 0.5);
            } else {
                v.x = (a.x + b.x) / 2;
                v.y = (a.y + b.y) / 2;
                v.z = (a.z + b.z) / 2;
            }
            v.base = halfColour(a.base, b.base);
            v.offset = halfColour(a.offset, b.offset);
            changed = changed || a.x != b.x || a.y != b.y || a.z != b.z || a.base != b.base || a.offset != b.offset;
            if (!solid) continue;
            corners.try_emplace(placeOf(b), Corner{pointOf(a) - pointOf(b), v});
            if (s.list == 0) place.add(a, b, area / double(moved.size()));
        }
    }
    // A piece without a pair: the game cut it at the edge of the view, for example, and cuts it elsewhere in each picture.
    // It goes with the place when the corners that it shares do, else with these, so that no hole opens beside it.
    if (!alone.empty()) place.solve();
    for (const uint32_t i : alone) {
        auto& vertices = out.strips[i].vertices;
        if (std::any_of(vertices.begin(), vertices.end(), [](const Vertex& v) { return !(v.z > 0); })) continue;
        Point sum;
        size_t found = 0;
        bool withPlace = bool(place);
        for (const auto& v : vertices)
            if (const auto it = corners.find(placeOf(v)); it != corners.end()) {
                sum = sum + it->second.move;
                ++found;
                withPlace = withPlace && place.error(pointOf(v), pointOf(v) + it->second.move) < kExact;
            }
        if (!found && !withPlace) continue;
        ++stats.joined;
        if (found == vertices.size()) { // the same place, drawn otherwise
            const double area = areaOf(after.strips[i]);
            stats.pairedArea += area;
            if (after.strips[i].list == 0) stats.pairedSolid += area;
        }
        std::vector<Point> points;
        bool behind = false, far = false;
        for (const auto& v : vertices) {
            const Point p = pointOf(v);
            const auto it = corners.find(placeOf(v));
            const Point move = it != corners.end() ? it->second.move : withPlace ? place.before(p) - p : sum * (1 / double(found));
            points.push_back(p + move * 0.5);
            behind = behind || points.back().w < kNear / 2;
            if (it == corners.end() && points.back().w > 0 && outside(v.x, kWidth) == 0 && outside(v.y, kHeight) == 0)
                far = far || std::hypot(points.back().x / points.back().w + 320 - v.x, points.back().y / points.back().w + 240 - v.y) > kWorldMove / 2;
        }
        if (far) continue; // nobody would move it so
        if (behind) {
            out.strips[i] = cutNear(out.strips[i], points);
            continue;
        }
        for (size_t n = 0; n < points.size(); ++n) {
            const Vertex b = vertices[n];
            if (const auto it = corners.find(placeOf(b)); it != corners.end()) { // the very same numbers as its neighbour
                vertices[n].x = it->second.middle.x;
                vertices[n].y = it->second.middle.y;
                vertices[n].z = it->second.middle.z;
                continue;
            }
            put(vertices[n], points[n]);
            if (withPlace) corners.try_emplace(placeOf(b), Corner{(points[n] - pointOf(b)) * 2, vertices[n]});
        }
    }
    if (result) *result = stats;
    if (!changed || stats.share() < kShare) return std::nullopt;
    return out;
}

} // namespace ib::pvr
