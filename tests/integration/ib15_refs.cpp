// SPDX-License-Identifier: MIT
// IB15.1 references: the game boots from the disc with a fixed console clock,
// plays the IB06 route and records, every STEP fields, hashes of the displayed
// picture, the main RAM, the audio so far, the voice events, the interrupt
// order and the disc reads. `capture` writes them (private data: outside the
// repository); `check` runs again and compares line by line, so each later cut
// of IB15 must give the same game or explain the difference. `repeat` needs no
// file: two runs must match, and a run whose first press comes one poll later
// must be reported from that press on. `everyblock` (IB15.4) runs the devices
// after every block, without the event deadline, and must give the same game; a
// deadline a little late must be reported. With IB_COMPILED=1 the bootstrap, the
// copied routines and the sound driver are the compiled ones, and any
// interpreted instruction is a failure.
#include "compiled_inputs.hpp"
#include "ib/port/providers.hpp"
#include "legacy/disc/gdi_disc.hpp"
#include "system/pvr/pvr_render.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {
uint64_t fnv(uint64_t h, const void* data, size_t n) {
    const auto* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}
constexpr uint64_t kSeed = 0xcbf29ce484222325ull;

struct Route {
    std::vector<std::pair<uint32_t, uint32_t>> buttons, stick;
};
Route readRoute(const fs::path& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot open route " + path.string());
    Route r;
    std::string word;
    while (in >> word) {
        uint32_t a = 0, b = 0;
        if (word == "press" && in >> a >> std::hex >> b >> std::dec) r.buttons.emplace_back(a, b);
        else if (word == "stick" && in >> a >> std::hex >> b >> std::dec) r.stick.emplace_back(a, b);
        else if ((word == "capture" || word == "every" || word == "max") && in >> a) {}
        else throw std::runtime_error("invalid route entry: " + word);
    }
    return r;
}

class HashAudio final : public ib::port::AudioSink {
public:
    void play(const ib::port::AudioBlock& b) override { hash = fnv(hash, b.stereo.data(), b.stereo.size_bytes()); }
    uint64_t hash = kSeed;
};

class HashFrames final : public ib::port::FrameSink {
public:
    void present(const ib::port::FrameView& f) override {
        const uint32_t size[2] = {uint32_t(f.width), uint32_t(f.height)};
        last = fnv(fnv(kSeed, size, sizeof size), f.rgba.data(), f.rgba.size() * 4);
        ++shown;
    }
    uint64_t last = kSeed, shown = 0;
};

class HashDisc final : public ib::port::DiscSource {
public:
    explicit HashDisc(ib::port::DiscSource& inner) : inner_(inner) {}
    std::vector<ib::port::DiscTrack> tracks() const override { return inner_.tracks(); }
    ib::port::SectorRead read(uint32_t fad, uint32_t count, std::span<uint8_t> out) override {
        const auto r = inner_.read(fad, count, out);
        const uint32_t key[2] = {fad, count};
        hash = fnv(hash, key, sizeof key);
        sectors += count;
        return r;
    }
    std::string describe() const override { return inner_.describe(); }
    uint64_t hash = kSeed, sectors = 0;

private:
    ib::port::DiscSource& inner_;
};

// When the devices run: at the deadline the bus computes (the product), after every block, or
// a tenth of a millisecond after each deadline (the negative case).
enum class Devices { onEvents, everyBlock, late };

std::vector<std::string> run(const Route& route, const char* gdi, const char* flash, uint64_t fields, uint64_t step,
                             Devices devices = Devices::onEvents) {
    ib::legacy::GdiDisc tracks(gdi);
    HashDisc disc(tracks);
    ib::boot::HybridMachine::Inputs in;
    in.disc = &disc;
    in.flash = flash;
    static const ib::port::FixedClock clock(1'600'000'000);
    in.clock = &clock;
    ib::boot::HybridMachine m(withCompiledCode(in));
    uint32_t polls = 0;
    ib::port::FunctionPad pad([&] {
        ++polls;
        uint32_t pressed = 0, stick = 0x8080;
        for (auto& [poll, mask] : route.buttons) if (poll <= polls) pressed = mask;
        for (auto& [poll, xy] : route.stick) if (poll <= polls) stick = xy;
        ib::port::PadState st;
        st.buttons = uint16_t(pressed);
        st.stickX = uint8_t(stick);
        st.stickY = uint8_t(stick >> 8);
        return st;
    });
    m.bus.pad = &pad;
    HashAudio audio;
    m.aica.audio = &audio;
    HashFrames frames;
    m.attachFrames(frames);
    uint64_t voices = kSeed, voiceCount = 0;
    m.aica.onVoice = [&](const ib::aica::Aica::VoiceEvent& e) {
        const uint64_t v[3] = {e.sample, e.channel, uint64_t(e.kind)};
        voices = fnv(voices, v, sizeof v);
        ++voiceCount;
    };
    std::vector<ib::boot::BootBus::TraceEntry> trace;
    m.bus.trace = &trace;
    uint64_t traceHash = kSeed, traceCount = 0;
    std::vector<std::string> lines;
    uint64_t& deadline = m.bus.deviceDeadline();
    uint64_t postponed = 0;
    for (uint64_t mark = step; mark <= fields; mark += step) {
        while (m.bus.fields < mark) {
            if (devices == Devices::everyBlock) deadline = 0;
            else if (devices == Devices::late && deadline && deadline != postponed) postponed = deadline += 20000;
            try { m.step(); } catch (const std::exception& e) { throw std::runtime_error(m.describe(e)); }
        }
        // The bits in order, without the cycle: the cycle is an estimate a later stage may change.
        for (const auto& t : trace) traceHash = fnv(traceHash, &t.bits, sizeof t.bits);
        traceCount += trace.size();
        trace.clear();
        m.aica.flushAudio();
        std::ostringstream line;
        char buf[64];
        auto h = [&](uint64_t v) { std::snprintf(buf, sizeof buf, "%016llx", (unsigned long long)v); return std::string(buf); };
        if (const char* dump = std::getenv("IB15_RAM_DUMP")) // diagnostics: the RAM at each line
            std::ofstream(fs::path(dump) / ("ram_" + std::to_string(mark) + ".bin"), std::ios::binary)
                .write(reinterpret_cast<const char*>(m.bus.ram.data()), std::streamsize(m.bus.ram.size()));
        line << "field=" << mark << " polls=" << polls << " frame=" << h(frames.last) << " shown=" << frames.shown
             << " ram=" << h(fnv(kSeed, m.bus.ram.data(), m.bus.ram.size())) << " audio=" << h(audio.hash)
             << " samples=" << m.aica.samples << " voices=" << voiceCount << " voice_hash=" << h(voices)
             << " irq=" << traceCount << " irq_hash=" << h(traceHash) << " sectors=" << disc.sectors
             << " disc_hash=" << h(disc.hash);
        lines.push_back(line.str());
    }
    const uint64_t arm = m.aica.cpu().interpreted;
    std::printf("native_sdk_calls=%llu service_calls=%llu outside_services=%llu\n", (unsigned long long)m.nativeCalls,
                (unsigned long long)m.bus.serviceCalls, (unsigned long long)m.bus.outsideContract);
    std::printf("blocks=%llu interpreted_instructions=%llu arm_interpreted=%llu compiled=%d\n", (unsigned long long)m.blocks,
                (unsigned long long)m.interpreted, (unsigned long long)arm, int(compiledRequested()));
    if (compiledRequested() && (m.interpreted || arm)) throw std::runtime_error("the compiled configuration reached an interpreter");
    return lines;
}
}

namespace {
size_t compare(const std::vector<std::string>& ref, const std::vector<std::string>& lines, size_t& first, bool print) {
    size_t differing = 0;
    first = std::max(ref.size(), lines.size());
    for (size_t i = 0; i < std::max(ref.size(), lines.size()); ++i) {
        const std::string a = i < ref.size() ? ref[i] : "(none)", b = i < lines.size() ? lines[i] : "(none)";
        if (a == b) continue;
        first = std::min(first, i);
        if (differing++ < 8 && print) std::printf("reference: %s\nnow:       %s\n", a.c_str(), b.c_str());
    }
    return differing;
}
uint32_t pollsAt(const std::string& line) { return uint32_t(std::stoul(line.substr(line.find("polls=") + 6))); }

int repeat(const Route& route, const char* gdi, const char* flash, uint64_t fields, uint64_t step) {
    const auto one = run(route, gdi, flash, fields, step), two = run(route, gdi, flash, fields, step);
    size_t first = 0;
    const size_t differing = compare(one, two, first, true);
    std::printf("lines=%zu differing=%zu\n", one.size(), differing);
    // The comparison must notice a changed game: the same route with each entry one poll later.
    Route late = route;
    for (auto& b : late.buttons) ++b.first;
    for (auto& s : late.stick) ++s.first;
    const size_t changed = compare(one, run(late, gdi, flash, fields, step), first, false);
    const uint32_t press = route.buttons.empty() ? 0 : route.buttons.front().first;
    const bool afterPress = press && changed && pollsAt(one[first]) >= press;
    std::printf("one poll later: differing=%zu first at line %zu (first press at poll %u)\n", changed, first, press);
    const bool ok = !one.empty() && !differing && afterPress;
    std::printf(ok ? "repeat ok\n" : "repeat FAILED\n");
    return ok ? 0 : 1;
}

int everyBlock(const Route& route, const char* gdi, const char* flash, uint64_t fields, uint64_t step) {
    const auto events = run(route, gdi, flash, fields, step);
    size_t first = 0;
    const size_t differing = compare(events, run(route, gdi, flash, fields, step, Devices::everyBlock), first, true);
    std::printf("devices after every block: lines=%zu differing=%zu\n", events.size(), differing);
    const size_t late = compare(events, run(route, gdi, flash, fields, step, Devices::late), first, false);
    std::printf("devices late: differing=%zu\n", late);
    const bool ok = !events.empty() && !differing && late;
    std::printf(ok ? "events ok\n" : "events FAILED\n");
    return ok ? 0 : 1;
}
} // namespace

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    if (!(((mode == "repeat" || mode == "everyblock") && argc == 7) || ((mode == "capture" || mode == "check") && argc == 8))) {
        std::cerr << "usage: ib15_refs capture|check ROUTE GDI FLASH FIELDS STEP REFERENCE_FILE\n"
                     "       ib15_refs repeat|everyblock ROUTE GDI FLASH FIELDS STEP\n";
        return 2;
    }
    try {
        const Route route = readRoute(argv[2]);
        const uint64_t fields = std::stoull(argv[5]), step = std::stoull(argv[6]);
        if (!step) throw std::runtime_error("STEP must be above zero");
        if (mode == "repeat") return repeat(route, argv[3], argv[4], fields, step);
        if (mode == "everyblock") return everyBlock(route, argv[3], argv[4], fields, step);
        const auto lines = run(route, argv[3], argv[4], fields, step);
        const fs::path file = argv[7];
        if (mode == "capture") {
            if (file.has_parent_path()) fs::create_directories(file.parent_path());
            std::ofstream out(file, std::ios::trunc);
            for (const auto& l : lines) out << l << '\n';
            if (!out.flush()) throw std::runtime_error("cannot write " + file.string());
            std::printf("references captured: %zu lines\n", lines.size());
            return 0;
        }
        std::ifstream in(file);
        if (!in) throw std::runtime_error("no reference file " + file.string());
        std::vector<std::string> ref;
        for (std::string l; std::getline(in, l);) {
            if (!l.empty() && l.back() == '\r') l.pop_back(); // a reference written on Windows, read on Linux
            if (!l.empty()) ref.push_back(l);
        }
        size_t first = 0;
        const size_t differing = compare(ref, lines, first, true);
        std::printf("lines=%zu differing=%zu\n", lines.size(), differing);
        const bool ok = !lines.empty() && !differing;
        std::printf(ok ? "references ok\n" : "references FAILED\n");
        return ok ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << "ib15_refs failed: " << e.what() << '\n';
        return 1;
    }
}
