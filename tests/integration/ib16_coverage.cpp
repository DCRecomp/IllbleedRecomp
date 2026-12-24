// SPDX-License-Identifier: MIT
// IB16.2: what a session went through, and the end of the game, on the real disc.
// `route` plays a route and checks the watcher against the machine: every routine that the
// game calls must be in the list made from its code. `ending` takes the game to its credits
// (no route plays the whole game: when the title goes to its next scene, the test puts the
// scene of the credits there) and lets the game's own code run them to the end; the two
// signals must appear, neither before its time, and each one alone must not be the end.
#include "compiled_inputs.hpp"
#include "ib/port/providers.hpp"
#include "legacy/disc/gdi_disc.hpp"
#include "system/machine/coverage.hpp"
#include "system/machine/session_run.hpp"
#include "sh4/ops.hpp"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

using namespace ib;
using boot::SceneTable;

namespace {
constexpr uint32_t kSceneState = 0x8c1af634; // 1: running
constexpr uint32_t kEndingFlag = 0x8c1a3a49; // bit 0 chooses the credits
constexpr uint64_t kFree = 1500;             // the route ends; buttons are pressed to leave the title
constexpr uint32_t kTitleNext = 4;           // the scene after the title

int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what.c_str());
    failures += !ok;
}
struct Route { std::vector<std::pair<uint32_t, uint32_t>> buttons, stick; };
Route readRoute(const char* path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot open the route");
    Route r;
    for (std::string word; in >> word;) {
        uint32_t a = 0, b = 0;
        in >> a;
        if (word != "press" && word != "stick") continue;
        in >> std::hex >> b >> std::dec;
        (word == "press" ? r.buttons : r.stick).emplace_back(a, b);
    }
    return r;
}
struct Blank final : native::render::Backend {
    const char* name() const override { return "none"; }
    bool render(const native::render::RenderList& l, std::vector<uint32_t>& p) override {
        p.assign(size_t(l.frame.width) * l.frame.height, 0xff000000u);
        return true;
    }
};
// The game with a watcher and a player that follows a route.
struct Game {
    legacy::GdiDisc disc;
    boot::CoverageRecorder watch;
    port::FixedClock clock{2'400'000'000u};
    boot::VmuDevice card;
    Blank blank;
    std::unique_ptr<boot::HybridMachine> m;
    uint64_t field = 0;
    uint32_t reads = 0;
    bool press = false; // instead of the route
    port::FunctionPad pad;
    Game(const char* gdi, const Route& route)
        : disc(gdi), watch(disc), pad([this, &route] {
              ++reads;
              port::PadState s;
              uint32_t buttons = 0, stick = 0x8080;
              if (press) buttons = field / 30 % 2 ? (field / 60 % 2 ? port::PadStart : port::PadA) : 0;
              else {
                  for (auto& [p, v] : route.buttons) if (p <= reads) buttons = v;
                  for (auto& [p, v] : route.stick) if (p <= reads) stick = v;
              }
              s.buttons = uint16_t(buttons);
              s.stickX = uint8_t(stick);
              s.stickY = uint8_t(stick >> 8);
              return s;
          }) {
        boot::HybridMachine::Inputs in;
        in.disc = &watch;
        in.clock = &clock;
        m = std::make_unique<boot::HybridMachine>(withCompiledCode(in));
        m->bus.vmu = &card;
        m->bus.renderBackend = &blank;
        m->bus.pad = &pad;
        watch.attach(*m);
    }
    void run() {
        ++field;
        try { boot::runField(*m); } catch (const std::exception& e) { throw std::runtime_error(m->describe(e)); }
        watch.field(*m);
    }
    uint32_t scene() { return m->bus.read32(SceneTable::kIndex); }
    boot::Coverage seen() const { return watch.result(*m); }
};

void route(const Route& r, const char* gdi, uint64_t fields) {
    Game g(gdi, r);
    std::set<uint32_t> called;
    // A call: the block before ended in a jsr or a bsr, whose return address is now in PR.
    uint32_t before = ~0u;
    g.m->onBlock = [&](uint32_t pc) {
        const uint32_t at = ((pc & 0x1fffffff) - 0x0c010000) / 2;
        const uint32_t back = ((g.m->state.pr & 0x1fffffff) - 0x0c010000) / 2; // the word after the delay slot
        if (at < image::wordCount && back >= 2 && back < image::wordCount && at != back && before < back - 1 && before / 128 == (back - 2) / 128) {
            bool straight = true; // nothing else ends the block on the way, as the end of its page of 128 words
            for (uint32_t i = before; i < back - 2 && straight; ++i) {
                const auto* info = hh::sh4::lookup(image::words[i]);
                straight = info && !info->has_delay_slot && info->fmt != hh::sh4::OperandFmt::branch_disp8;
            }
            const uint16_t w = image::words[back - 2];
            if (straight && ((w & 0xf0ff) == 0x400b || (w & 0xf000) == 0xb000)) called.insert(0x8c010000 + 2 * at);
        }
        before = at;
    };
    const auto start = std::chrono::steady_clock::now();
    while (g.field < fields) g.run();
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    const auto c = g.seen();
    size_t ran = 0, listed = 0, marked = 0;
    for (const auto& [at, seen] : c.routines) ran += seen;
    for (uint32_t at : called) {
        const auto known = c.routines.find(at);
        listed += known != c.routines.end();
        if (known == c.routines.end()) std::printf("not listed: %08x\n", at);
        else marked += known->second;
    }
    std::printf("%llu fields in %.1f s; routines: %zu of %zu ran; called %zu, listed %zu, marked %zu\n", (unsigned long long)fields, seconds, ran,
                c.routines.size(), called.size(), listed, marked);
    check(called.size() > 500 && listed * 100 >= called.size() * 98, "the list has the routines the game calls");
    check(marked == listed, "and the ones that were called are marked");
    check(ran < c.routines.size() && ran >= marked, "not all of them ran");
    size_t whole = 0, some = 0;
    for (const auto& [path, f] : c.files) { whole += f.sectors && f.seen() == f.sectors; some += !f.read.empty(); }
    std::printf("files: %zu read, %zu whole, of %zu\n", some, whole, c.files.size());
    check(c.files.size() > 2000 && some > 20 && some < 200, "the files of the first minutes");
    check(c.files.count("1ST_READ.BIN") && c.files.at("1ST_READ.BIN").seen() == c.files.at("1ST_READ.BIN").sectors, "the program was read whole");
    for (const auto& [id, s] : c.scenes) if (s.fields) std::printf("scene %u %s: %llu\n", id, s.name.c_str(), (unsigned long long)s.fields);
    check(c.scenes.size() == SceneTable::kCount && c.scenes.at(15).name == "FORM014" && c.scenes.at(15).fields > 0 && !c.scenes.at(36).fields, "the scenes");
    for (const auto& [id, n] : c.services) std::printf("service %u: %llu\n", id, (unsigned long long)n);
    check(!c.end.disc && !c.end.memory, "no end of the game");
    check(boot::Coverage::parse(c.text()).text() == c.text(), "written and read back");
}

void ending(const Route& r, const char* gdi, char which) {
    { // Each signal alone.
        Game g(gdi, r);
        uint8_t& state = g.m->bus.ram[SceneTable::kCreditsState & 0xffffff];
        uint8_t* scene = &g.m->bus.ram[SceneTable::kIndex & 0xffffff];
        state = SceneTable::kCreditsOver;
        g.watch.field(*g.m);
        check(!g.seen().end.memory, "the last state means nothing in another scene");
        scene[0] = SceneTable::kCredits;
        state = 5;
        g.watch.field(*g.m);
        check(!g.seen().end.memory, "nor the scene before its last state");
        state = SceneTable::kCreditsOver;
        g.watch.field(*g.m);
        check(g.seen().end.memory == 3 && !g.seen().end.both(), "the memory alone is not the end");
        Game d(gdi, r);
        std::vector<uint8_t> sector(2048);
        const auto files = port::scanDisc(d.disc).files;
        auto read = [&](const std::string& name, unsigned percent) {
            for (const auto& f : files) {
                const uint32_t n = (f.size + 2047) / 2048;
                if (f.path.ends_with(name)) for (uint32_t s = 0; s < n * percent / 100; ++s) d.watch.read(f.fad + s, 1, sector);
            }
            d.watch.field(*d.m);
        };
        const std::string names = which == 'A' ? "STAFF_FE.DAT" : "STAFF_TE.DAT", music = which == 'A' ? "FORM033A.ADX" : "FORM033B.ADX";
        read(music, 100);
        check(!d.seen().end.disc, "the music without the names is not the end");
        read(which == 'A' ? "STAFF_TE.DAT" : "STAFF_FE.DAT", 100);
        check(!d.seen().end.disc, "nor with the names of the other ending");
        read(names, 100);
        d.watch.field(*d.m);
        check(d.seen().end.disc && d.seen().end.which == which && !d.seen().end.both(), "the disc alone is not the end");
        Game part(gdi, r);
        for (const auto& f : files) {
            const uint32_t n = (f.size + 2047) / 2048;
            if (f.path.ends_with(names) || f.path.ends_with(music))
                for (uint32_t s = 0; s < (f.path.ends_with(names) ? n : n * 94 / 100); ++s) part.watch.read(f.fad + s, 1, sector);
        }
        part.watch.field(*part.m);
        check(!part.seen().end.disc, "nor the music cut before its end");
    }
    Game g(gdi, r);
    auto& ram = g.m->bus.ram;
    const uint8_t& state = ram[SceneTable::kCreditsState & 0xffffff];
    uint64_t credits = 0, over = 0;
    while (g.field < 16000 && !over) {
        g.press = g.field >= kFree && !credits;
        if (g.press && g.scene() == kTitleNext && g.m->bus.read32(kSceneState) == 1) {
            g.m->bus.write32(SceneTable::kIndex, SceneTable::kCredits);
            credits = g.field;
            g.press = false;
        }
        if (credits && !state) {
            uint8_t& flags = ram[kEndingFlag & 0xffffff];
            flags = uint8_t((flags & ~1) | (which == 'B'));
        }
        // In the second ending the player keeps pressing buttons: the credits do not end sooner.
        if (which == 'B' && credits && g.field > credits + 300) g.press = true;
        g.run();
        if (credits && state == SceneTable::kCreditsOver) over = g.field;
        if (credits && g.field > credits + 300 && g.scene() != SceneTable::kCredits && !over) {
            check(false, "the credits were left at field " + std::to_string(g.field));
            break;
        }
        if (g.field == credits + 6000) check(state == 1 && !g.seen().end.disc && !g.seen().end.memory, "no end in the middle of the credits");
    }
    const auto c = g.seen();
    std::printf("credits from field %llu to %llu; signals: memory %llu, disc %llu, ending %c\n", (unsigned long long)credits, (unsigned long long)over,
                (unsigned long long)c.end.memory, (unsigned long long)c.end.disc, c.end.which ? c.end.which : '-');
    for (const auto& [path, f] : c.files)
        if (!f.read.empty() && (path.find("STAFF_") != std::string::npos || path.find("FORM033") != std::string::npos))
            std::printf("%s: %u of %u\n", path.c_str(), f.seen(), f.sectors);
    check(credits && over > credits + 10000, "the game ran the credits to their end");
    check(c.end.both() && c.end.memory == over && c.end.which == which, "both signals, and the right ending");
    check(c.end.disc > credits + 10000 && c.end.disc <= over, "the disc says it only near the end");
    check(c.scenes.at(SceneTable::kCredits).fields > 10000, "the scene of the credits");
    // A button leaves the credits: the game goes on by itself.
    g.press = true;
    for (int i = 0; i < 200 && g.scene() == SceneTable::kCredits; ++i) g.run();
    check(g.scene() != SceneTable::kCredits, "the game leaves the credits");
}
} // namespace

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    if (argc != 5 || (mode != "route" && mode != "ending")) {
        std::cerr << "usage: ib16_coverage route ROUTE GDI FIELDS | ending ROUTE GDI A|B\n";
        return 2;
    }
    try {
        const Route r = readRoute(argv[2]);
        if (mode == "route") route(r, argv[3], std::stoull(argv[4]));
        else ending(r, argv[3], argv[4][0]);
    } catch (const std::exception& e) {
        std::printf("FAILED: %s\n", e.what());
        return 1;
    }
    std::printf(failures ? "coverage FAILED\n" : "coverage ok\n");
    return failures ? 1 : 0;
}
