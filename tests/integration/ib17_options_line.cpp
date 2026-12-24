// SPDX-License-Identifier: MIT
// IB17.2: the PC SETTINGS line in the real OPTIONS screen, from the user's disc, with a renderer that only keeps the
// numbers of what it is told to draw. The same route plays without the line, with the option off, and with the line;
// then what the game received in the last one plays again without the line, as a recording does.
#include "compiled_inputs.hpp"
#include "ib/options_line.hpp"
#include "ib/port/providers.hpp"
#include "ib/port/session.hpp"
#include "legacy/disc/gdi_disc.hpp"
#include "system/machine/session_run.hpp"

#include <algorithm>
#include <functional>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using ib::native::OptionsLine;
using ib::port::PadState;
namespace render = ib::native::render;

uint64_t mix(uint64_t h, const void* data, size_t n) {
    const auto* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}
struct Numbers final : render::Backend {
    std::vector<uint64_t> frames;
    const char* name() const override { return "numbers"; }
    bool render(const render::RenderList& l, std::vector<uint32_t>& p) override {
        uint64_t h = mix(0xcbf29ce484222325ull, l.vertices.data(), l.vertices.size() * sizeof(render::Vertex));
        for (const auto& d : l.draws) {
            const uint32_t v[] = {d.first, d.count, uint32_t(d.state.texture), d.state.srcFactor, d.state.dstFactor, d.state.list};
            h = mix(h, v, sizeof v);
        }
        frames.push_back(h);
        p.assign(size_t(l.frame.width) * l.frame.height, 0xff000000u);
        return true;
    }
};

enum class How { Without, Off, On };
struct Result {
    std::vector<uint32_t> digests;
    std::vector<uint64_t> frames;
    std::vector<PadState> received;
    std::vector<uint64_t> opened;            // reads at which the settings were asked for
    std::vector<std::pair<int, bool>> stops; // game line and focus on the added line, before each press
    uint64_t changed = 0;                    // frames with the line
    bool tuning = false;                     // PICTURE TUNING was opened
};
Result play(const char* gdi, uint64_t reads, How how, const std::vector<uint64_t>& looks, const std::function<PadState(uint64_t)>& player) {
    ib::legacy::GdiDisc disc(gdi);
    ib::boot::HybridMachine::Inputs in;
    in.disc = &disc;
    const ib::port::FixedClock clock(2'400'000'000u);
    in.clock = &clock;
    in = withCompiledCode(in);
    Numbers numbers;
    OptionsLine line;
    Result r;
    ib::boot::HybridMachine m(in);
    m.bus.renderBackend = &numbers;
    if (how != How::Without)
        m.bus.editRender = [&]() -> ib::pvr::RenderEdit {
            if (how == How::Off) return {};
            return [&, look = line.look()](render::RenderList& l) {
                const bool drawn = OptionsLine::draw(l, look);
                line.shown(drawn);
                r.changed += drawn;
            };
        };
    ib::boot::FieldDigest digest;
    uint64_t made = 0;
    ib::port::FunctionPad pad([&] {
        PadState s = player(++made);
        const auto screen = OptionsLine::screenIn(m.bus.ram);
        if (how == How::On) s = line.filter(s, screen);
        if (line.takeOpen()) r.opened.push_back(made);
        if (std::find(looks.begin(), looks.end(), made) != looks.end()) r.stops.push_back({screen.open ? screen.line : -1, line.selected()});
        r.tuning |= m.bus.ram[0x1a41ec] == 29 && m.bus.ram[0x16e4c4] == 1;
        digest.poll(s);
        r.received.push_back(s);
        return s;
    });
    m.bus.pad = &pad;
    while (made < reads) {
        try { ib::boot::runField(m); } catch (const std::exception& e) { throw std::runtime_error(m.describe(e)); }
        r.digests.push_back(digest.field(m));
    }
    r.frames = std::move(numbers.frames);
    return r;
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: ib17_options_line ROUTE GDI\n";
        return 2;
    }
    try {
        int failures = 0;
        const auto check = [&](bool ok, const std::string& what) {
            std::cout << (ok ? "ok      " : "FAILED  ") << what << '\n';
            failures += !ok;
        };
        const auto route = ib::port::readRoute(argv[1]);
        const auto player = [&](uint64_t read) { return route.at(uint32_t(read)); };
        const std::vector<uint64_t> looks{1099, 1159, 1219, 1279, 1339, 1399, 1459, 1519, 1579, 1639};
        const auto run = [&](How how) { return std::async(std::launch::async, [&, how] { return play(argv[2], route.end, how, looks, player); }); };
        auto a = run(How::Without), b = run(How::Off), c = run(How::On);
        const Result without = a.get(), off = b.get(), on = c.get();

        check(off.digests == without.digests && off.frames == without.frames, "option off: the same game and the same drawing in every frame");
        const std::vector<std::pair<int, bool>> expected{{0, false}, {1, false}, {2, false}, {3, false}, {3, true}, {3, true},
                                                         {4, false}, {3, true}, {3, false}, {-1, false}};
        check(on.stops == expected, "the six lines in order, down and up");
        if (on.stops != expected) for (auto [l, s] : on.stops) std::cout << "        line " << l << (s ? " added" : "") << '\n';
        check(on.opened == std::vector<uint64_t>{1340}, "A on the line asks for the settings, once");
        check(on.tuning, "A on PICTURE TUNING still opens it");
        check(on.changed > 100, "frames with the line: " + std::to_string(on.changed));
        size_t first = 0;
        while (first < std::min(on.frames.size(), without.frames.size()) && on.frames[first] == without.frames[first]) ++first;
        check(first > 300, "nothing changes in the frames before OPTIONS: " + std::to_string(first));

        const Result again = play(argv[2], route.end, How::Without, looks,
                                  [&](uint64_t read) { return read <= on.received.size() ? on.received[read - 1] : PadState{}; });
        check(again.digests == on.digests, "what the game received gives the same game without the line, " + std::to_string(on.digests.size()) + " fields");
        check(without.digests != on.digests, "and the route by itself gives another game (negative case)");
        std::cout << (failures ? "FAILED\n" : "options line ok\n");
        return failures ? 1 : 0;
    } catch (const std::exception& e) {
        std::cerr << "FAILED: " << e.what() << '\n';
        return 1;
    }
}
