// SPDX-License-Identifier: MIT
// IB15.5b: distinct pictures per second of game time on a recorded route, and what each second read
// from the disc. A picture counts when its list of drawings differs from the one before, so the number
// does not depend on the graphics card or on the speed of the computer.
//   ib15_rate measure ROUTE GDI FLASH SECONDS CYCLES IDLE
//   ib15_rate check   ROUTE GDI FLASH SECONDS FIRST_SECOND MINIMUM
//   ib15_rate waits   ROUTE GDI FLASH SECONDS
// `check` runs twice: with the product's cost per block every second from FIRST_SECOND on must show
// MINIMUM pictures; with the old cost of 20 cycles some must not (negative case). The exception is a
// loading pause of the game itself: a second that read the disc and in which the game did not read the
// controller at every field.
// `waits` plays the route with every pass of the wait loop run and with the idle ones only counted: after each second
// the memories, the processor, the clock and the number of blocks must be equal.
#include "compiled_inputs.hpp"
#include "ib/port/providers.hpp"
#include "legacy/disc/gdi_disc.hpp"
#include "system/machine/hybrid_machine.hpp"
#include "system/pvr/pvr_render.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Route { std::vector<std::pair<uint32_t, uint32_t>> buttons, stick; };
Route readRoute(const char* path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot open the route");
    Route r;
    for (std::string word; in >> word;) {
        uint32_t a = 0, b = 0;
        if (word == "press" && in >> a >> std::hex >> b >> std::dec) r.buttons.emplace_back(a, b);
        else if (word == "stick" && in >> a >> std::hex >> b >> std::dec) r.stick.emplace_back(a, b);
        else if (word == "capture" && in >> a) continue;
        else throw std::runtime_error("invalid route entry: " + word);
    }
    return r;
}
class CountingDisc final : public ib::port::DiscSource {
public:
    explicit CountingDisc(ib::port::DiscSource& inner) : inner_(inner) {}
    std::vector<ib::port::DiscTrack> tracks() const override { return inner_.tracks(); }
    ib::port::SectorRead read(uint32_t fad, uint32_t count, std::span<uint8_t> out) override {
        sectors += count;
        return inner_.read(fad, count, out);
    }
    std::string describe() const override { return inner_.describe(); }
    uint64_t sectors = 0;
private:
    ib::port::DiscSource& inner_;
};
struct NoPicture final : ib::native::render::Backend {
    const char* name() const override { return "none"; }
    bool render(const ib::native::render::RenderList& l, std::vector<uint32_t>& p) override {
        p.assign(size_t(l.frame.width) * l.frame.height, 0xff000000u);
        return true;
    }
};
struct Second { unsigned pictures = 0; uint32_t polls = 0; uint64_t sectors = 0; };

struct Waits { bool skip = true; uint64_t skipped = 0; std::vector<uint64_t> states; }; // one state for each second

uint64_t stateOf(ib::boot::HybridMachine& m) {
    uint64_t h = 1469598103934665603ull;
    const auto mix = [&](const void* data, size_t bytes) {
        uint64_t v = 0;
        const auto* p = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < bytes; i += sizeof v) {
            v = 0;
            std::memcpy(&v, p + i, std::min(sizeof v, bytes - i));
            h = (h ^ v) * 0x9E3779B97F4A7C15ull;
            h ^= h >> 29;
        }
    };
    m.bus.finishRender();
    for (const auto* memory : {&m.bus.ram, &m.bus.soundRam, &m.bus.vram}) mix(memory->data(), memory->size());
    const auto& s = m.state;
    mix(s.r, sizeof s.r);
    mix(s.fr, sizeof s.fr);
    for (const uint64_t v : {uint64_t(s.pc), uint64_t(s.pr), uint64_t(s.sr), uint64_t(s.t()), uint64_t(s.macl), uint64_t(s.mach), m.bus.cycles(), m.blocks}) mix(&v, sizeof v);
    return h;
}

std::vector<Second> measure(const Route& route, const char* gdi, const char* flash, uint64_t seconds, unsigned cycles, unsigned idle, Waits* waits = nullptr) {
    ib::legacy::GdiDisc tracks(gdi);
    CountingDisc disc(tracks);
    ib::boot::HybridMachine::Inputs in;
    in.disc = &disc;
    in.flash = flash;
    static const ib::port::FixedClock clock(1'600'000'000);
    in.clock = &clock;
    in.blockCycles = cycles;
    in.idleCycles = idle;
    ib::boot::HybridMachine m(withCompiledCode(in));
    if (waits) m.skipFlagWaits = waits->skip;
    NoPicture none;
    m.bus.renderBackend = &none;
    uint32_t polls = 0;
    ib::port::FunctionPad pad([&] {
        ++polls;
        ib::port::PadState st;
        uint32_t stick = 0x8080;
        for (auto& [poll, mask] : route.buttons) if (poll <= polls) st.buttons = uint16_t(mask);
        for (auto& [poll, xy] : route.stick) if (poll <= polls) stick = xy;
        st.stickX = uint8_t(stick);
        st.stickY = uint8_t(stick >> 8);
        return st;
    });
    m.bus.pad = &pad;
    std::vector<Second> out(1);
    uint64_t last = 0;
    m.bus.onDisplayList = [&](const ib::pvr::DisplayList& dl) {
        const auto l = ib::pvr::buildRenderList(dl, [&](uint32_t r) { return m.bus.reg(r); }, m.bus.vram);
        uint64_t h = 1469598103934665603ull;
        const auto mix = [&](uint64_t v) { h = (h ^ v) * 0x9E3779B97F4A7C15ull; h ^= h >> 29; };
        for (const auto& v : l.vertices) {
            uint32_t w[sizeof v / 4];
            std::memcpy(w, &v, sizeof w);
            for (const auto x : w) mix(x);
        }
        for (const auto& d : l.draws) { mix(d.count); mix(d.state.texture >= 0 ? l.textures[size_t(d.state.texture)]->key : 1); }
        if (h != last) ++out.back().pictures;
        last = h;
    };
    const auto start = std::chrono::steady_clock::now();
    for (uint64_t s = 0; s < seconds; ++s) {
        const uint32_t polls0 = polls;
        const uint64_t sectors0 = disc.sectors;
        while (m.bus.fields < (s + 1) * 60) {
            try { m.step(); } catch (const std::exception& e) { throw std::runtime_error(m.describe(e)); }
        }
        out.back().polls = polls - polls0;
        out.back().sectors = disc.sectors - sectors0;
        if (waits) waits->states.push_back(stateOf(m));
        if (s + 1 < seconds) out.emplace_back();
    }
    std::string text = "cycles=" + std::to_string(cycles) + " idle=" + std::to_string(idle) + " second:pictures/polls/sectors";
    for (size_t s = 0; s < out.size(); ++s)
        text += " " + std::to_string(s) + ":" + std::to_string(out[s].pictures) + "/" + std::to_string(out[s].polls) + "/" +
                std::to_string(out[s].sectors);
    if (waits) waits->skipped = m.skippedPasses;
    std::printf("%s\nblocks=%llu idle_passes=%llu skipped=%llu wall=%.1f s\n", text.c_str(), (unsigned long long)m.blocks, (unsigned long long)m.idlePasses,
                (unsigned long long)m.skippedPasses,
                std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    std::fflush(stdout);
    return out;
}
// Seconds outside a loading pause that show fewer than `minimum` pictures.
unsigned slow(const std::vector<Second>& seconds, size_t first, unsigned minimum) {
    unsigned n = 0;
    for (size_t s = first; s < seconds.size(); ++s) n += (!seconds[s].sectors || seconds[s].polls >= 60) && seconds[s].pictures < minimum;
    return n;
}
}

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    if (!((mode == "measure" && argc == 8) || (mode == "check" && argc == 8) || (mode == "waits" && argc == 6))) {
        std::cerr << "usage: ib15_rate measure ROUTE GDI FLASH SECONDS CYCLES IDLE\n"
                     "       ib15_rate check ROUTE GDI FLASH SECONDS FIRST_SECOND MINIMUM\n"
                     "       ib15_rate waits ROUTE GDI FLASH SECONDS\n";
        return 2;
    }
    try {
        const Route route = readRoute(argv[2]);
        const uint64_t seconds = std::stoull(argv[5]);
        if (mode == "measure") {
            measure(route, argv[3], argv[4], seconds, unsigned(std::stoul(argv[6])), unsigned(std::stoul(argv[7])));
            return 0;
        }
        if (mode == "waits") {
            using ib::boot::HybridMachine;
            Waits all{.skip = false}, some;
            auto slowRun = std::async(std::launch::async, [&] { measure(route, argv[3], argv[4], seconds, HybridMachine::kBlockCycles, HybridMachine::kIdleCycles, &all); });
            measure(route, argv[3], argv[4], seconds, HybridMachine::kBlockCycles, HybridMachine::kIdleCycles, &some);
            slowRun.get();
            size_t same = 0;
            while (same < seconds && all.states[same] == some.states[same]) ++same;
            const bool ok = same == seconds && some.skipped && !all.skipped;
            std::printf("equal seconds: %zu of %llu\nwaits %s\n", same, (unsigned long long)seconds, ok ? "ok" : "FAILED");
            return ok ? 0 : 1;
        }
        const size_t first = std::stoull(argv[6]);
        const unsigned minimum = unsigned(std::stoul(argv[7]));
        auto old = std::async(std::launch::async, [&] { return measure(route, argv[3], argv[4], seconds, 20, 0); });
        const auto now = measure(route, argv[3], argv[4], seconds, ib::boot::HybridMachine::kBlockCycles, ib::boot::HybridMachine::kIdleCycles);
        const unsigned slowNow = slow(now, first, minimum), slowOld = slow(old.get(), first, minimum);
        std::printf("slow seconds: now=%u with 20 cycles=%u\n", slowNow, slowOld);
        const bool ok = !slowNow && slowOld;
        std::printf(ok ? "rate ok\n" : "rate FAILED\n");
        return ok ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << "ib15_rate failed: " << e.what() << '\n';
        return 1;
    }
}
