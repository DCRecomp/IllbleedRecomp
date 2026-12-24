// SPDX-License-Identifier: MIT
// IB16.0: a session is recorded from the disc with a route as the player, and
// played again. Three replays must be the same game; a changed input, start
// clock, save or state must be reported at the field where it enters the game;
// a cut recording must replay up to its last complete field; and the renderer
// must not change the game. `write` leaves the session in a folder, so an
// installed Illbleed.exe can replay it. `campaign` (IB16.1) plays three linked
// sessions, the second cut and the third from its save, and checks them.
#include "campaign.hpp"
#include "compiled_inputs.hpp"
#include "ib/port/providers.hpp"
#include "ib/save_store.hpp"
#include "legacy/disc/gdi_disc.hpp"
#include "system/machine/session_run.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using ib::port::Session;

namespace {
struct Route { std::vector<std::pair<uint32_t, uint32_t>> buttons, stick; };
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
// No route reaches a save of the game yet, so the card is written from outside at one field.
constexpr uint64_t kCardWrite = 300;
void writeCard(ib::boot::VmuDevice& card, uint8_t value) {
    card.flash[1000] = value;
    ++card.blockWrites;
    card.dirty = true;
}
struct Saves { std::vector<uint8_t> flash, card; };

// Plays the route with the software renderer and records it. `polls`: reads made until the end of each field.
// `from`: the saves it starts from, when they are not a new console's; `cut`: the program stops without ending the session.
struct Start { uint32_t clock = 2'400'000'000u; Saves from; bool cut = false; uint8_t write = 0x5a; Saves* end = nullptr; };
Saves record(const fs::path& file, const Route& route, const char* gdi, uint64_t fields, bool writes, std::vector<uint64_t>& polls,
             const Start& how = {}) {
    ib::legacy::GdiDisc disc(gdi);
    ib::boot::HybridMachine::Inputs in;
    in.disc = &disc;
    const ib::port::FixedClock clock(how.clock);
    in.clock = &clock;
    in.flashImage = how.from.flash;
    in = withCompiledCode(in);
    ib::boot::HybridMachine m(in);
    ib::boot::VmuDevice card;
    if (!how.from.card.empty()) card.flash = how.from.card;
    m.bus.vmu = &card;
    m.bus.asyncRender = true; // as the game does
    const Saves start{m.firmware.flash(), card.flash};
    ib::boot::SessionRecorder session(file, "teste", clock.secondsSince1950(), in, m, card);
    uint32_t made = 0;
    std::chrono::duration<double, std::micro> cost{0};
    ib::port::FunctionPad pad([&] {
        ++made;
        uint32_t pressed = 0, stick = 0x8080;
        for (auto& [p, mask] : route.buttons) if (p <= made) pressed = mask;
        for (auto& [p, xy] : route.stick) if (p <= made) stick = xy;
        ib::port::PadState s;
        s.buttons = uint16_t(pressed);
        s.stickX = uint8_t(stick);
        s.stickY = uint8_t(stick >> 8);
        session.poll(s);
        return s;
    });
    m.bus.pad = &pad;
    ib::boot::CardSaver saver;
    for (uint64_t f = 1; f <= fields; ++f) {
        if (writes && f == kCardWrite) writeCard(card, how.write);
        try { ib::boot::runField(m); } catch (const std::exception& e) { throw std::runtime_error(m.describe(e)); }
        const auto before = std::chrono::steady_clock::now();
        session.field(m);
        cost += std::chrono::steady_clock::now() - before;
        polls.push_back(made);
        if (saver.field(card)) {
            session.save(card);
            card.dirty = false;
            if (how.end) how.end->card = card.flash;
        }
    }
    if (how.cut) return start;
    session.end(ib::port::SessionEnd::Closed, card, m);
    if (how.end) *how.end = {m.firmware.flash(), card.flash};
    std::printf("cost of recording: %.1f us per field\n", cost.count() / double(fields));
    return start;
}
std::string slurp(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
}

// Three sessions of the real game in one campaign: closed after a save, cut after another save, and one that goes on from it.
int campaign(const Route& route, const char* gdi, uint64_t fields, const fs::path& folder) {
    using ib::app::Campaign;
    const std::string program(64, '0');
    fs::remove_all(folder); // of the last run of this test
    auto c = Campaign::create(folder, true);
    for (int n = 0; n < 3; ++n) {
        const auto next = c.begin("teste", program);
        Start how;
        how.clock += uint32_t(n) * 5000;
        how.from = {ib::app::flashStoreIn(next.folder / "inicio").load().data, ib::app::cardStoreIn(next.folder / "inicio").load().data};
        how.cut = n == 1;
        how.write = uint8_t(0x5a + n);
        Saves end;
        how.end = &end;
        std::vector<uint64_t> polls;
        const Saves start = record(next.folder / Campaign::kRecording, route, gdi, n == 1 ? fields - 30 : fields, n < 2, polls, how);
        if (end.flash.empty()) end.flash = start.flash;
        if (end.card.empty()) end.card = start.card;
        if (ib::app::flashStoreIn(next.folder / "inicio").save(start.flash) || ib::app::cardStoreIn(next.folder / "inicio").save(start.card) ||
            ib::app::flashStoreIn(next.folder / "fim").save(end.flash) || ib::app::cardStoreIn(next.folder / "fim").save(end.card))
            throw std::runtime_error("cannot write the saves");
        c.finish();
    }
    // The write to the card comes from outside, so its value has to be told: each session writes its own.
    std::atomic<bool> other{false};
    auto replay = [&](const Session& s, const std::vector<uint8_t>& flash, const std::vector<uint8_t>& card, const std::function<void(uint64_t)>& progress) {
        ib::legacy::GdiDisc disc(gdi);
        ib::boot::HybridMachine::Inputs in;
        in.disc = &disc;
        const unsigned n = (s.header.clock - Start{}.clock) / 5000;
        ib::boot::ReplayOptions options;
        options.progress = [&](uint64_t field, uint64_t) { progress(field); };
        options.coverage = true; // as the product: watching must not change the game
        options.beforeField = [&, n](uint64_t field, ib::boot::HybridMachine&, ib::boot::VmuDevice& to) {
            if (field == kCardWrite && n < 2) writeCard(to, uint8_t(0x5a + n + (other && n == 1 ? 9 : 0)));
        };
        return ib::boot::replaySession(withCompiledCode(in), s, flash, card, options);
    };
    Campaign::Check check;
    check.program = program;
    const auto good = c.verify(replay, check);
    std::fputs(c.report(good).c_str(), stdout);
    const bool seen = good.seen && !good.complete && good.seen->fields == good.fields && good.seen->files.at("1ST_READ.BIN").seen() > 0 &&
                      good.seen->scenes.at(0).fields > 0;
    c.writeReport(good);
    other = true;
    const auto bad = c.verify(replay, check);
    std::fputs(c.report(bad).c_str(), stdout);
    // The recording goes to disk once a second: the session cut 30 fields early is good up to the second before.
    const bool ok = seen && good.ok() && good.sessions.size() == 3 && good.fields == 3 * fields - 60 && good.notes.size() == 1 && !bad.ok() &&
                    bad.problems.size() == 1 && bad.problems[0].find("sessão 2") == 0 &&
                    bad.problems[0].find("o cartão de memória não é o gravado") != std::string::npos;
    std::printf("fields %llu, notes %zu, problems %zu then %zu\n", (unsigned long long)good.fields, good.notes.size(), good.problems.size(), bad.problems.size());
    std::printf(ok ? "campaign ok\n" : "campaign FAILED\n");
    return ok ? 0 : 1;
}

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    if ((mode != "check" && mode != "write" && mode != "campaign") || argc != 6) {
        std::cerr << "usage: ib16_session check|write|campaign ROUTE GDI FIELDS FOLDER\n";
        return 2;
    }
    try {
        const Route route = readRoute(argv[2]);
        const char* gdi = argv[3];
        const uint64_t fields = std::stoull(argv[4]);
        const fs::path folder = argv[5], file = folder / "gravacao.txt";
        if (mode == "campaign") return campaign(route, gdi, fields, folder);
        if (mode == "write" && fs::exists(file)) throw std::runtime_error("the folder already has a recording");
        fs::create_directories(folder);
        fs::remove(file); // of the last run of this test
        std::vector<uint64_t> polls;
        const Saves start = record(file, route, gdi, fields, mode == "check", polls);
        ib::native::SaveStore flash(folder / "inicio", "flash", 0x48534c46, 128 * 1024);
        ib::native::SaveStore card(folder / "inicio", "vmu_a1", 0x31554d56, ib::boot::VmuDevice::kSize);
        fs::create_directories(folder / "inicio");
        if (flash.save(start.flash) || card.save(start.card)) throw std::runtime_error("cannot write the starting saves");
        const Session good = ib::port::readSession(file);
        std::printf("recorded: fields=%zu polls=%llu inputs=%zu saves=%zu bytes=%zu\n", good.digests.size(),
                    (unsigned long long)good.polls, good.inputs.size(), good.saves.size(), slurp(file).size());
        if (mode == "write") return 0;
        if (good.digests.size() != fields || good.inputs.size() < 4 || good.saves.size() != 1) throw std::runtime_error("the route recorded too little");

        struct Case { std::string name; Session session; uint64_t field = 0; bool draw = false; uint8_t written = 0x5a; };
        std::vector<Case> cases;
        cases.push_back({"drawn by software", good, 0, true});
        for (int i = 1; i <= 3; ++i) cases.push_back({"repeat " + std::to_string(i), good});
        // Field in which a poll happens.
        auto fieldOf = [&](uint64_t poll) { return uint64_t(std::lower_bound(polls.begin(), polls.end(), poll) - polls.begin()) + 1; };
        const size_t middle = good.inputs.size() / 2;
        { // one press one poll later
            Case c{"one input one poll later", good, fieldOf(good.inputs[middle].poll)};
            ++c.session.inputs[middle].poll;
            cases.push_back(c);
        }
        { // another button
            Case c{"one input with another button", good, fieldOf(good.inputs[middle].poll)};
            c.session.inputs[middle].state.buttons ^= ib::port::PadB;
            cases.push_back(c);
        }
        { // one state of the recording changed
            Case c{"one digest changed", good, fields - 7};
            c.session.digests[fields - 8] ^= 1;
            cases.push_back(c);
        }
        { // a clock one hour later enters the game by the console clock
            Case c{"another clock", good, 1};
            c.session.header.clock += 3600;
            cases.push_back(c);
        }
        { // a save that did not happen
            Case c{"a save that did not happen", good, 100};
            c.session.saves.insert(c.session.saves.begin(), {100, 1});
            cases.push_back(c);
        }
        cases.push_back({"a save with other contents", good, good.saves[0].field, false, 0x5b});
        { // a save missing from the recording
            Case c{"a save that was not recorded", good, good.saves[0].field};
            c.session.saves.clear();
            cases.push_back(c);
        }
        { // the final card is another one
            Case c{"another final card", good, fields + 1};
            c.session.end->card ^= 1;
            cases.push_back(c);
        }
        { // the program stopped while writing: half of the file
            const std::string text = slurp(file);
            const fs::path half = folder / "metade.txt";
            std::ofstream(half, std::ios::binary | std::ios::trunc) << text.substr(0, text.size() / 2);
            Case c{"cut recording", ib::port::readSession(half)};
            fs::remove(half);
            if (c.session.end || !c.session.torn || c.session.digests.empty() || c.session.digests.size() >= fields)
                throw std::runtime_error("the cut recording was not read as interrupted");
            cases.push_back(c);
        }
        struct Software final : ib::native::render::Backend { // never draws: the frame falls to the software model
            const char* name() const override { return "software"; }
            bool render(const ib::native::render::RenderList&, std::vector<uint32_t>&) override { return false; }
        };
        auto run = [&](const Case& c) {
            ib::legacy::GdiDisc disc(gdi);
            ib::boot::HybridMachine::Inputs in;
            in.disc = &disc;
            Software software;
            ib::boot::ReplayOptions options;
            if (c.draw) options.backend = &software;
            options.beforeField = [&c](uint64_t field, ib::boot::HybridMachine&, ib::boot::VmuDevice& card) { if (field == kCardWrite) writeCard(card, c.written); };
            return ib::boot::replaySession(withCompiledCode(in), c.session, start.flash, start.card, options);
        };
        bool ok = true;
        std::vector<std::promise<ib::boot::ReplayResult>> results(cases.size());
        std::atomic<size_t> next{0};
        std::vector<std::future<void>> workers;
        for (int w = 0; w < 4; ++w) // four at a time; the slow ones are first
            workers.push_back(std::async(std::launch::async, [&] {
                for (size_t i; (i = next++) < cases.size();)
                    try { results[i].set_value(run(cases[i])); } catch (...) { results[i].set_exception(std::current_exception()); }
            }));
        for (size_t i = 0; i < cases.size(); ++i) {
            const Case& c = cases[i];
            const auto r = results[i].get_future().get();
            const bool right = c.field ? !r.same && r.field == c.field : r.same && r.fields == c.session.digests.size();
            std::printf("%s: %s, matched=%llu", c.name.c_str(), r.same ? "same" : "different", (unsigned long long)r.fields);
            if (!r.same) std::printf(", at field %llu (expected %llu), poll %llu: %s", (unsigned long long)r.field,
                                     (unsigned long long)c.field, (unsigned long long)r.pollAt, r.what.c_str());
            std::printf("%s\n", right ? "" : "  <- WRONG");
            ok &= right;
        }
        // Another card at the start is refused before the game runs.
        bool refused = false;
        try {
            Saves other = start;
            other.card[0] ^= 1;
            ib::legacy::GdiDisc disc(gdi);
            ib::boot::HybridMachine::Inputs in;
            in.disc = &disc;
            ib::boot::replaySession(withCompiledCode(in), good, other.flash, other.card);
        } catch (const std::exception& e) { refused = true; std::printf("another starting card: %s\n", e.what()); }
        ok &= refused;
        std::printf(ok ? "session ok\n" : "session FAILED\n");
        return ok ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << "ib16_session failed: " << e.what() << '\n';
        return 1;
    }
}
