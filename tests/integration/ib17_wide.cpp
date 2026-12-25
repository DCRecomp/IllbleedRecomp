// SPDX-License-Identifier: MIT
// IB17.3: the 16:9 picture on a real route, from the user's disc, with a renderer that only looks at what it is told to
// draw. The game must be the same in every frame, the window must get the wide picture and the console the 4:3 one.
#include "compiled_inputs.hpp"
#include "ib/port/providers.hpp"
#include "ib/port/session.hpp"
#include "legacy/disc/gdi_disc.hpp"
#include "system/machine/session_run.hpp"
#include "system/pvr/wide_picture.hpp"

#include <algorithm>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace render = ib::native::render;
struct Looking final : render::Backend {
    uint64_t pictures = 0, wide = 0, beyond = 0; // all, with 854 columns, and with something at both new sides
    const char* name() const override { return "looking"; }
    bool render(const render::RenderList& l, std::vector<uint32_t>& p) override {
        ++pictures;
        if (l.frame.width == 640 + 2 * ib::pvr::kWideSide) {
            ++wide;
            bool left = false, right = false;
            for (const auto& v : l.vertices) {
                left |= v.x >= 0 && v.x < float(ib::pvr::kWideSide);
                right |= v.x > 640 + float(ib::pvr::kWideSide) && v.x <= float(l.frame.width);
            }
            beyond += left && right;
        }
        p.assign(size_t(l.frame.width) * l.frame.height, 0xff000000u);
        return true;
    }
};
struct Window final : ib::port::FrameSink {
    uint64_t wide = 0, console = 0, wrong = 0;
    void present(const ib::port::FrameView& v) override {
        const int width = v.wide ? 640 + 2 * int(ib::pvr::kWideSide) : 640;
        if (v.rgba.empty()) return;
        ++(v.wide ? wide : console);
        wrong += v.width != width || v.rgba.size() != size_t(v.width) * size_t(v.height);
    }
};
struct Result { std::vector<uint32_t> digests; Looking drawn; Window window; };

Result play(const char* gdi, const ib::port::InputRoute& route, uint32_t side) {
    ib::legacy::GdiDisc disc(gdi);
    ib::boot::HybridMachine::Inputs in;
    in.disc = &disc;
    const ib::port::FixedClock clock(2'400'000'000u);
    in.clock = &clock;
    in = withCompiledCode(in);
    Result r;
    ib::boot::HybridMachine m(in);
    m.bus.renderBackend = &r.drawn;
    m.bus.renderSide = side;
    m.bus.asyncRender = true; // as the game does
    m.attachFrames(r.window);
    ib::boot::FieldDigest digest;
    uint32_t reads = 0;
    ib::port::FunctionPad pad([&] {
        const auto s = route.at(++reads);
        digest.poll(s);
        return s;
    });
    m.bus.pad = &pad;
    while (reads < route.end) {
        try { ib::boot::runField(m); } catch (const std::exception& e) { throw std::runtime_error(m.describe(e)); }
        r.digests.push_back(digest.field(m));
    }
    return r;
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "usage: ib17_wide ROUTE GDI READS\n";
        return 2;
    }
    try {
        int failures = 0;
        const auto check = [&](bool ok, const std::string& what) {
            std::cout << (ok ? "ok      " : "FAILED  ") << what << '\n';
            failures += !ok;
        };
        auto route = ib::port::readRoute(argv[1]);
        route.end = uint32_t(std::stoul(argv[3]));
        auto a = std::async(std::launch::async, [&] { return play(argv[2], route, 0); });
        const Result on = play(argv[2], route, ib::pvr::kWideSide), off = a.get();
        check(on.digests == off.digests, "the same game in every one of " + std::to_string(on.digests.size()) + " fields");
        check(off.drawn.wide == 0 && off.window.wide == 0, "option off: no wide picture");
        check(on.drawn.pictures == off.drawn.pictures && on.drawn.wide > 1000, "wide pictures: " + std::to_string(on.drawn.wide));
        check(on.drawn.beyond > 1000, "with something at both new sides: " + std::to_string(on.drawn.beyond));
        check(on.window.wide > 1000 && on.window.wrong == 0 && off.window.wrong == 0,
              "the window gets " + std::to_string(on.window.wide) + " wide pictures and " + std::to_string(on.window.console) + " of 4:3");
        std::cout << (failures ? "FAILED\n" : "wide picture ok\n");
        return failures ? 1 : 0;
    } catch (const std::exception& e) {
        std::cerr << "FAILED: " << e.what() << '\n';
        return 1;
    }
}
