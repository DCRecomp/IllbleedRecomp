// SPDX-License-Identifier: MIT
// IB17.6: the pictures between two of the game, on a route from the user's disc. A picture counts when the window
// gets pixels different from those of the field before, so the number is of what the player sees.
//   ib17_smooth check   ROUTE GDI READS FIRST LAST
//   ib17_smooth measure ROUTE GDI READS [SCALE SAMPLES SIDE [CSV]]
//   ib17_smooth pictures ROUTE GDI READS SCALE SAMPLES SIDE OUT EVERY
// `check` plays the route without and with them, with a renderer that draws only what identifies each picture. The
// game (every field, its sound, its picture memory and its card) must be the same, a recording made without them must
// play again with them, drawing by software with the option turned off and on during the game must change nothing in it,
// and in the reads FIRST to LAST the window must get at least 57 pictures in every second with them and at most 32
// without (negative case).
// `measure` uses the graphics card and prints pictures per second and host times; run it on a calm computer.
// `pictures` saves, every EVERY fields, four fields in a row as the window gets them with the card (RGBA; the size is
// in the name), to look at what is drawn between two pictures. They are private data of the disc: only under tmp/.
#include "compiled_inputs.hpp"
#include "ib/port/providers.hpp"
#include "ib/port/session.hpp"
#include "legacy/disc/gdi_disc.hpp"
#include "system/machine/session_run.hpp"
#ifdef IB_HAS_VULKAN
#include "ib/vulkan_backend.hpp"
#endif

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace fs = std::filesystem;
namespace render = ib::native::render;
using Clock = std::chrono::steady_clock;
double msSince(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }
uint64_t mix(uint64_t h, uint64_t v) { return (std::rotl(h, 27) ^ v) * 0x9E3779B97F4A7C15ull; }

// Draws the identity of the list as 64 black or white columns, which every picture format of the game keeps.
struct Marking final : render::Backend {
    const char* name() const override { return "marking"; }
    bool render(const render::RenderList& l, std::vector<uint32_t>& p) override {
        uint64_t h = 1;
        for (const auto& v : l.vertices) {
            h = mix(h, uint64_t(std::bit_cast<uint32_t>(v.x)) << 32 | std::bit_cast<uint32_t>(v.y));
            h = mix(h, uint64_t(std::bit_cast<uint32_t>(v.z)) << 32 | v.base);
            h = mix(h, uint64_t(std::bit_cast<uint32_t>(v.u)) << 32 | std::bit_cast<uint32_t>(v.v));
            h = mix(h, v.offset);
        }
        for (const auto& d : l.draws) h = mix(h, uint64_t(d.count) << 32 ^ (d.state.texture >= 0 ? l.textures[size_t(d.state.texture)]->key : 1));
        h ^= h >> 31;
        p.assign(size_t(l.frame.width) * l.frame.height, 0xff000000u);
        for (unsigned b = 0; b < 64; ++b)
            for (unsigned y = 0; y < 4; ++y) if (h >> b & 1) p[size_t(y) * l.frame.width + b] = 0xffffffffu;
        return true;
    }
};
// The last picture of each turn, as the window of the game shows it.
struct Window final : ib::port::FrameSink {
    uint64_t picture = 0, presents = 0, every = 0;
    fs::path out;
    void present(const ib::port::FrameView& v) override {
        if (every && presents % every < 4 && !v.rgba.empty()) {
            char name[64];
            std::snprintf(name, sizeof name, "%06llu_%dx%d.rgba", (unsigned long long)presents, v.width, v.height);
            std::ofstream(out / name, std::ios::binary).write(reinterpret_cast<const char*>(v.rgba.data()), std::streamsize(v.rgba.size() * 4));
        }
        ++presents;
        uint64_t h = 1;
        for (size_t i = 0; i + 1 < v.rgba.size(); i += 2) h = mix(h, uint64_t(v.rgba[i]) << 32 | v.rgba[i + 1]);
        picture = v.rgba.empty() ? 0 : h;
    }
};
struct Sound final : ib::port::AudioSink {
    uint64_t samples = 0, digest = 1;
    void play(const ib::port::AudioBlock& b) override {
        samples += b.stereo.size() / 2;
        for (const auto s : b.stereo) digest = mix(digest, uint16_t(s));
    }
};
struct Field { uint32_t reads = 0; uint64_t picture = 0; uint64_t renders = 0, middles = 0; double ms = 0; };
struct Result {
    std::vector<uint32_t> digests;
    std::vector<uint64_t> memory; // the picture memory after every second
    std::vector<Field> fields;
    Sound sound;
    std::vector<uint8_t> card, startFlash;
    uint64_t presents = 0, middles = 0, renders = 0, blocks = 0;
    double middleMs = 0, renderMs = 0, waitMs = 0;
};
struct Options {
    bool smooth = false;
    render::Backend* backend = nullptr;
    bool software = false;  // drawn without a backend
    unsigned turned = 0;    // the option changes every so many fields, as when a PC does not keep up
    unsigned scale = 1, samples = 1;
    uint32_t side = 0;
    fs::path record; // a recording of the session
    bool memory = true;
    fs::path pictures; // where to save them
    uint64_t every = 0;
};

Result play(const char* gdi, const ib::port::InputRoute& route, const Options& how) {
    ib::legacy::GdiDisc disc(gdi);
    ib::boot::HybridMachine::Inputs in;
    in.disc = &disc;
    const ib::port::FixedClock clock(2'400'000'000u);
    in.clock = &clock;
    in = withCompiledCode(in);
    Result r;
    Window window;
    window.out = how.pictures;
    window.every = how.every;
    Marking marking;
    ib::boot::HybridMachine m(in);
    ib::boot::VmuDevice card;
    m.bus.vmu = &card;
    r.startFlash = m.firmware.flash();
    m.bus.renderBackend = how.software ? nullptr : how.backend ? how.backend : &marking;
    m.bus.renderSide = how.side;
    m.bus.renderScale = how.scale;
    m.bus.renderSamples = how.samples;
    m.bus.renderMiddle = how.smooth;
    m.bus.asyncRender = true; // as the game does
    m.aica.audio = &r.sound;
    m.attachFrames(window);
    std::unique_ptr<ib::boot::SessionRecorder> session;
    if (!how.record.empty()) session = std::make_unique<ib::boot::SessionRecorder>(how.record, "teste", clock.secondsSince1950(), in, m, card);
    ib::boot::FieldDigest digest;
    uint32_t reads = 0;
    ib::port::FunctionPad pad([&] {
        const auto s = route.at(++reads);
        digest.poll(s);
        if (session) session->poll(s);
        return s;
    });
    m.bus.pad = &pad;
    while (reads < route.end) {
        const auto started = Clock::now();
        if (how.turned && r.fields.size() % how.turned == 0) m.bus.renderMiddle = r.fields.size() / how.turned % 2 == 0;
        try { ib::boot::runField(m); } catch (const std::exception& e) { throw std::runtime_error(m.describe(e)); }
        r.fields.push_back({reads, window.picture, m.bus.renders, m.bus.middles, msSince(started)});
        r.digests.push_back(digest.field(m));
        if (session) session->field(m);
        if (how.memory && r.fields.size() % 60 == 0) {
            m.bus.finishRender();
            uint64_t h = 1;
            for (size_t i = 0; i < m.bus.vram.size(); i += 8) h = mix(h, *reinterpret_cast<const uint64_t*>(m.bus.vram.data() + i));
            r.memory.push_back(h);
        }
    }
    m.bus.finishRender();
    if (session) session->end(ib::port::SessionEnd::Closed, card, m);
    m.aica.audio = nullptr;
    m.bus.onDisplay = nullptr;
    r.card = card.flash;
    r.presents = window.presents;
    r.middles = m.bus.middles;
    r.renders = m.bus.renders;
    r.blocks = m.blocks;
    r.middleMs = m.bus.middleSeconds * 1000;
    r.renderMs = m.bus.renderSeconds * 1000;
    r.waitMs = m.bus.renderWaitSeconds * 1000;
    return r;
}
// Plays a recording again with the pictures in between on.
bool replay(const char* gdi, const fs::path& file, const Result& first, uint64_t& middles) {
    const auto session = ib::port::readSession(file);
    ib::legacy::GdiDisc disc(gdi);
    ib::boot::HybridMachine::Inputs in;
    in.disc = &disc;
    in = withCompiledCode(in);
    Marking marking;
    Window window;
    ib::boot::SessionReplay again(in, session, first.startFlash, ib::boot::VmuDevice{}.flash);
    auto& m = again.machine();
    m.bus.renderBackend = &marking;
    m.bus.renderMiddle = true;
    m.bus.asyncRender = true;
    m.attachFrames(window);
    while (again.step()) {}
    middles = m.bus.middles;
    return again.result().same && again.result().fields == first.fields.size();
}

struct Second { uint32_t reads = 0; unsigned pictures = 0, renders = 0, middles = 0; };
std::vector<Second> seconds(const Result& r) {
    std::vector<Second> out;
    for (size_t f = 60; f < r.fields.size(); f += 60) {
        Second s;
        s.reads = r.fields[f].reads;
        for (size_t i = f - 59; i <= f; ++i) s.pictures += r.fields[i].picture != r.fields[i - 1].picture;
        s.renders = unsigned(r.fields[f].renders - r.fields[f - 60].renders);
        s.middles = unsigned(r.fields[f].middles - r.fields[f - 60].middles);
        out.push_back(s);
    }
    return out;
}
double pick(std::vector<double> v, double q) {
    if (v.empty()) return 0;
    std::sort(v.begin(), v.end());
    return v[size_t(q * double(v.size() - 1))];
}
// Fields from the first time the window shows a picture of the game without them to the first time with them.
std::vector<double> delays(const Result& off, const Result& on, uint32_t first, uint32_t last) {
    std::map<uint64_t, size_t> shown;
    for (size_t f = 0; f < off.fields.size(); ++f) shown.try_emplace(off.fields[f].picture, f);
    std::map<uint64_t, size_t> late;
    for (size_t f = 0; f < on.fields.size(); ++f) late.try_emplace(on.fields[f].picture, f);
    std::vector<double> out;
    for (const auto& [picture, f] : shown) {
        const auto it = late.find(picture);
        if (picture && it != late.end() && off.fields[f].reads >= first && off.fields[f].reads <= last) out.push_back(double(it->second) - double(f));
    }
    return out;
}
} // namespace

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    if (!(mode == "check" && argc == 7) && !(mode == "measure" && (argc == 5 || argc >= 8)) && !(mode == "pictures" && argc == 10)) {
        std::cerr << "usage: ib17_smooth check ROUTE GDI READS FIRST LAST\n"
                     "       ib17_smooth measure ROUTE GDI READS [SCALE SAMPLES SIDE [CSV]]\n"
                     "       ib17_smooth pictures ROUTE GDI READS SCALE SAMPLES SIDE OUT EVERY\n";
        return 2;
    }
    try {
        auto route = ib::port::readRoute(argv[2]);
        route.end = uint32_t(std::stoul(argv[4]));
        if (mode != "check") {
            Options how;
            how.memory = false;
            if (argc >= 8) {
                how.scale = unsigned(std::stoul(argv[5]));
                how.samples = unsigned(std::stoul(argv[6]));
                how.side = uint32_t(std::stoul(argv[7]));
            }
#ifdef IB_HAS_VULKAN
            render::VulkanBackend card;
            if (argc >= 8) {
                if (!card.available()) throw std::runtime_error("no graphics card");
                how.backend = &card;
                std::printf("%s, %ux, %u samples, side %u\n", card.device().c_str(), how.scale, how.samples, how.side);
            }
#endif
            if (mode == "pictures") {
                how.smooth = true;
                how.pictures = argv[8];
                how.every = std::stoull(argv[9]);
                fs::create_directories(how.pictures);
                const Result r = play(argv[3], route, how);
                std::printf("%zu fields, %llu pictures in between\n", r.fields.size(), (unsigned long long)r.middles);
                return 0;
            }
            const Result off = play(argv[3], route, how);
            how.smooth = true;
            const Result on = play(argv[3], route, how);
            const auto a = seconds(off), b = seconds(on);
            std::printf("same game: %s\n", off.digests == on.digests && off.sound.digest == on.sound.digest ? "yes" : "NO");
            std::puts("second  reads  game  before  after  between");
            for (size_t s = 0; s < std::min(a.size(), b.size()); ++s)
                std::printf("%6zu %6u %5u %7u %6u %8u\n", s, b[s].reads, a[s].renders, a[s].pictures, b[s].pictures, b[s].middles);
            for (const auto* r : {&off, &on}) {
                std::vector<double> ms;
                for (const auto& f : r->fields) ms.push_back(f.ms);
                std::printf("%s: field on the host median %.2f p95 %.2f p99 %.2f max %.2f ms; render %.2f ms each, between %.2f ms each (%llu), waited %.2f ms per field\n",
                            r == &off ? "off" : "on ", pick(ms, .5), pick(ms, .95), pick(ms, .99), pick(ms, 1), r->renderMs / double(std::max<uint64_t>(1, r->renders)),
                            r->middleMs / double(std::max<uint64_t>(1, r->middles)), (unsigned long long)r->middles, r->waitMs / double(r->fields.size()));
            }
            const auto d = delays(off, on, 0, UINT32_MAX);
            double sum = 0;
            for (const double x : d) sum += x;
            std::printf("delay: mean %.2f, longest %.0f fields (%zu pictures)\n", d.empty() ? 0 : sum / double(d.size()), pick(d, 1), d.size());
            if (argc >= 9) {
                std::FILE* csv = std::fopen(argv[8], "w");
                if (!csv) throw std::runtime_error("cannot write the table");
                std::fputs("field,reads,renders,off,on,middles,off_ms,on_ms\n", csv);
                for (size_t f = 0; f < std::min(off.fields.size(), on.fields.size()); ++f)
                    std::fprintf(csv, "%zu,%u,%llu,%016llx,%016llx,%llu,%.3f,%.3f\n", f, on.fields[f].reads, (unsigned long long)on.fields[f].renders,
                                 (unsigned long long)off.fields[f].picture, (unsigned long long)on.fields[f].picture, (unsigned long long)on.fields[f].middles,
                                 off.fields[f].ms, on.fields[f].ms);
                std::fclose(csv);
            }
            return 0;
        }

        int failures = 0;
        const auto check = [&](bool ok, const std::string& what) {
            std::cout << (ok ? "ok      " : "FAILED  ") << what << '\n';
            failures += !ok;
        };
        const auto first = uint32_t(std::stoul(argv[5])), last = uint32_t(std::stoul(argv[6]));
        const fs::path file = fs::absolute("ib17_smooth_" + fs::path(argv[2]).stem().string() + ".ibs");
        Options before, with, turned;
        turned.software = true;
        turned.turned = 37;
        before.record = file;
        with.smooth = true;
        auto other = std::async(std::launch::async, [&] { return play(argv[3], route, before); });
        auto third = std::async(std::launch::async, [&] { return play(argv[3], route, turned); });
        const Result on = play(argv[3], route, with), off = other.get(), soft = third.get();
        check(on.digests == off.digests && on.blocks == off.blocks, "the same game in every one of " + std::to_string(on.digests.size()) + " fields");
        check(on.sound.samples == off.sound.samples && on.sound.digest == off.sound.digest && on.sound.samples > 0,
              "the same sound: " + std::to_string(on.sound.samples) + " samples");
        check(on.memory == off.memory && on.memory.size() > 5, "the same picture memory in " + std::to_string(on.memory.size()) + " looks");
        check(on.card == off.card, "the same card");
        check(off.middles == 0 && on.middles > 100, "pictures in between: " + std::to_string(on.middles) + ", none without them");
        check(soft.digests == off.digests && soft.blocks == off.blocks && soft.sound.digest == off.sound.digest && soft.card == off.card && soft.middles > 30,
              "drawn by software and turned off and on every " + std::to_string(turned.turned) + " fields: the same game, with " + std::to_string(soft.middles) + " in between");
        unsigned least = 99, most = 0, looked = 0;
        const auto a = seconds(off), b = seconds(on);
        for (size_t s = 0; s < std::min(a.size(), b.size()); ++s) {
            if (b[s].reads < first || b[s].reads > last) continue;
            ++looked;
            least = std::min(least, b[s].pictures);
            most = std::max(most, a[s].pictures);
        }
        check(looked >= 3 && least >= 57, "with them, at least " + std::to_string(least) + " pictures in each of " + std::to_string(looked) + " seconds");
        check(looked >= 3 && most <= 32, "without them, at most " + std::to_string(most));
        const auto d = delays(off, on, first, last);
        check(d.size() > 30 && pick(d, 1) <= 1, "the game's own pictures come at most " + std::to_string(int(pick(d, 1))) + " field later");
        uint64_t middles = 0;
        check(replay(argv[3], file, off, middles) && middles == on.middles, "a recording made without them plays again with them, the same");
        fs::remove(file);
        std::cout << (failures ? "FAILED\n" : "smooth pictures ok\n");
        return failures ? 1 : 0;
    } catch (const std::exception& e) {
        std::cerr << "FAILED: " << e.what() << '\n';
        return 1;
    }
}
