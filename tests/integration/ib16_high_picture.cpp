// SPDX-License-Identifier: MIT
// Internal resolution on a real route, from the user's disc, with a renderer that draws nothing but numbers its
// pictures: the window must get the large one of the buffer on the screen in every field of the 3D game, and the game
// must be the same with and without it.
#include "compiled_inputs.hpp"
#include "ib/port/providers.hpp"
#include "ib/port/session.hpp"
#include "legacy/disc/gdi_disc.hpp"
#include "system/machine/session_run.hpp"

#include <algorithm>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace render = ib::native::render;
struct Numbering final : render::Backend {
    uint32_t pictures = 0; // the last one drawn; its number is the colour of all its pixels, by 32
    const char* name() const override { return "numbering"; }
    bool render(const render::RenderList& l, std::vector<uint32_t>& p) override {
        ++pictures;
        p.assign(size_t(l.frame.width) * l.frame.height, colour(pictures));
        return true;
    }
    bool renderHigh(const render::RenderList& l, const render::Quality& q, std::vector<uint32_t>& p, std::vector<uint32_t>& h) override {
        render(l, p);
        h.assign(size_t(l.frame.width) * l.frame.height * q.scale * q.scale, colour(pictures));
        return true;
    }
    // Green has 6 bits in the video memory of the game: the number modulo 32 survives the conversion.
    static uint32_t colour(uint32_t n) { return 0xff000000u | (n % 32) << 11; }
};
struct Window final : ib::port::FrameSink {
    uint64_t large = 0, console = 0, wrong = 0;
    std::vector<uint32_t> shown; // the number of the picture in each field
    std::vector<int> lines;      // and how many lines of the console's picture it has
    void present(const ib::port::FrameView& v) override {
        if (v.rgba.empty()) return;
        ++(v.width > 640 ? large : console);
        wrong += v.rgba.size() != size_t(v.width) * size_t(v.height);
        shown.push_back((v.rgba[v.rgba.size() / 2] >> 11) & 31);
        lines.push_back(v.width > 640 ? v.height * 640 / v.width : v.height);
    }
};
struct Result { std::vector<uint32_t> digests; Numbering drawn; Window window; };

Result play(const char* gdi, const ib::port::InputRoute& route, unsigned scale) {
    ib::legacy::GdiDisc disc(gdi);
    ib::boot::HybridMachine::Inputs in;
    in.disc = &disc;
    const ib::port::FixedClock clock(2'400'000'000u);
    in.clock = &clock;
    in = withCompiledCode(in);
    Result r;
    ib::boot::HybridMachine m(in);
    m.bus.renderBackend = &r.drawn;
    m.bus.renderScale = scale;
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
        std::cerr << "usage: ib16_high_picture ROUTE GDI READS\n";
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
        auto a = std::async(std::launch::async, [&] { return play(argv[2], route, 1); });
        const Result on = play(argv[2], route, 2), off = a.get();
        check(on.digests == off.digests, "the same game in every one of " + std::to_string(on.digests.size()) + " fields");
        check(off.window.large == 0 && off.window.wrong == 0 && on.window.wrong == 0, "at 1x there is no large picture");
        check(on.window.large > 1000 && on.window.console < 200,
              "at 2x the window gets " + std::to_string(on.window.large) + " large pictures and " + std::to_string(on.window.console) + " of the console");
        size_t other = on.window.shown.size() != off.window.shown.size();
        for (size_t i = 0; i < std::min(on.window.shown.size(), off.window.shown.size()); ++i) other += on.window.shown[i] != off.window.shown[i];
        check(!other, "each one is the picture that the console shows in that field; different: " + std::to_string(other));
        check(on.window.lines == off.window.lines, "with the same lines of it");
        std::cout << (failures ? "FAILED\n" : "high picture ok\n");
        return failures ? 1 : 0;
    } catch (const std::exception& e) {
        std::cerr << "FAILED: " << e.what() << '\n';
        return 1;
    }
}
