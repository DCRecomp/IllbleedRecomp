// SPDX-License-Identifier: MIT
// IB16.0: the recorded session file. What is written is what is read; a cut
// file is an interrupted session; a file changed out of order is refused.
#include "ib/port/session.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

namespace fs = std::filesystem;
using namespace ib::port;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::cerr << "FAILED: " << what << '\n'; ++failures; }
}
std::string slurp(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
void spill(const fs::path& p, const std::string& s) { std::ofstream(p, std::ios::binary | std::ios::trunc) << s; }
std::string refusal(const fs::path& p) {
    try { readSession(p); } catch (const std::exception& e) { return e.what(); }
    return {};
}
std::string swapped(std::string s, const std::string& a, const std::string& b) {
    const size_t at = s.find(a);
    check(at != std::string::npos, ("the test text has " + a).c_str());
    return at == std::string::npos ? s : s.replace(at, a.size(), b);
}
}

int main() {
    const fs::path dir = "session-test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    const fs::path file = dir / "gravacao.txt";
    const SessionHeader header{"0.16.0", 2412345678u, 10, 12000, 0xdeadbeef, 0x00000001, 0xffffffff};
    PadState start;
    start.buttons = PadStart;
    PadState walk;
    walk.stickX = 0;
    walk.stickY = 0xff;
    walk.triggerR = 0x80;
    {
        SessionWriter w(file, header);
        for (unsigned field = 1; field <= 150; ++field) {
            w.poll(field < 10 ? PadState{} : field < 14 ? start : walk);
            if (field % 2) w.poll(field < 10 ? PadState{} : field < 14 ? start : walk); // two reads in a field
            w.field(field * 0x01010101u);
            if (field == 70) w.save(0xabcdef01);
            if (field == 90) w.mark("fase 1\ncomeco");
        }
        w.end(SessionEnd::GameExit, 0x11, 0x22, "fim");
        bool refused = false;
        try { SessionWriter again(file, header); } catch (const std::exception&) { refused = true; }
        check(refused, "an existing recording is not overwritten");
    }
    const std::string good = slurp(file);
    const Session s = readSession(file);
    check(s.header == header, "header");
    check(s.digests.size() == 150 && s.digests[0] == 0x01010101u && s.digests[149] == 150 * 0x01010101u, "digests");
    check(s.inputs.size() == 2 && s.inputs[0].poll == 15 && s.inputs[0].state == start && s.inputs[1].poll == 21 &&
              s.inputs[1].state == walk, "inputs by poll, only when they change");
    check(s.polls == 225, "polls");
    check(s.saves == std::vector<Session::Save>{{70, 0xabcdef01}}, "save");
    check(s.marks == std::vector<Session::Mark>{{90, "fase 1 comeco"}}, "mark on one line");
    check(s.end && s.end->fields == 150 && s.end->polls == 225 && s.end->card == 0x11 && s.end->flash == 0x22 &&
              s.end->reason == SessionEnd::GameExit && s.end->text == "fim" && !s.torn, "end");

    // IB17-L2: English is written as before the languages; another one has its line, only there.
    check(good.starts_with("ILLBLEED-GRAVACAO 1\nversao 0.16.0\nrelogio 2412345678\ntempo 10 12000\ndisco deadbeef\nflash 00000001\ncartao ffffffff\njogo\ni 15 "),
          "the header of a game in English");
    {
        auto other = header;
        other.language = "pt-BR";
        other.texts = 0x0badcafe;
        const fs::path named = dir / "idioma.txt", wrong = dir / "idioma2.txt";
        SessionWriter(named, other).field(1);
        const std::string text = slurp(named);
        check(text.ends_with("\njogo\nl pt-BR 0badcafe\n") && readSession(named).header == other, "the language of the texts");
        spill(wrong, text + "l pt-BR 0badcafe\n");
        check(!refusal(wrong).empty(), "one language");
        for (const char* bad : {"l pt-BR\n", "l pt-BR zz\n", "l pt-BR 1 2\n"}) {
            spill(wrong, text.substr(0, text.find("l pt")) + bad);
            check(!refusal(wrong).empty(), "a language without its files");
        }
    }

    // Every possible cut is an interrupted session (or an incomplete beginning), never an error or a wrong end.
    const size_t body = good.find("jogo\n") + 5;
    const fs::path cut = dir / "cut.txt";
    bool cuts = true;
    for (size_t n = 0; n < good.size(); ++n) {
        spill(cut, good.substr(0, n));
        if (n < body) { cuts &= !refusal(cut).empty(); continue; }
        const Session part = readSession(cut);
        cuts &= !part.end && part.torn == (good[n - 1] != '\n') && part.digests.size() <= 150 &&
                std::equal(part.digests.begin(), part.digests.end(), s.digests.begin()) &&
                (part.inputs.empty() || part.inputs.back().poll <= part.polls);
    }
    check(cuts, "a cut file keeps what was complete");
    spill(cut, good.substr(0, good.find("\nc ") + 1) + std::string(300, '\0'));
    const Session zeros = readSession(cut);
    check(!zeros.end && zeros.torn && zeros.digests.size() == 150, "zeros after a power loss");

    // Changes that cannot come from a recording are refused with the line.
    const fs::path bad = dir / "bad.txt";
    const std::pair<const char*, const char*> changes[] = {
        {"GRAVACAO 1", "GRAVACAO 2"}, {"tempo 10 12000", "tempo 10"}, {"i 21 ", "i 15 "}, {"i 21 ", "i 9999 "},
        {"i 15 0008", "i 15 00zz"}, {"s 70 ", "s 71 "}, {"e 60 ", "e 61 "}, {"c 150 225", "c 151 225"}, {"jogo fim", "outro fim"},
        {"disco deadbeef", "disco deadbeef 1"}, {"m 90", "x 90"}};
    for (const auto& [from, to] : changes) {
        spill(bad, swapped(good, from, to));
        const std::string why = refusal(bad);
        check(why.find("line ") != std::string::npos, (std::string("refused: ") + from + " -> " + to).c_str());
    }
    spill(bad, good + "s 150 00000001\n");
    check(!refusal(bad).empty(), "text after the end");
    // A route: held values, both kinds at one poll, any order, the end and what is not a route.
    const fs::path way = dir / "route.txt";
    spill(way, "# two buttons\npress 10 8\npress 14 0\nstick 12 80ff\nstick 14 8080\ncapture 9\npress 12 4\nend 40\n");
    const auto route = readRoute(way);
    check(route.end == 40 && route.inputs.size() == 3, "route entries");
    check(route.at(9) == PadState{} && route.at(11).buttons == 8 && route.at(12).buttons == 4 && route.at(13).stickX == 0xff &&
              route.at(13).stickY == 0x80 && route.at(14) == PadState{} && route.at(1000) == PadState{}, "route values");
    for (const char* text : {"jump 3 4\n", "press 3\n", "press x 4\n", "press 3 12345\n", "end\n"}) {
        spill(way, text);
        bool refused = false;
        try { readRoute(way); } catch (const std::runtime_error&) { refused = true; }
        check(refused, (std::string("route refused: ") + text).c_str());
    }
    fs::remove_all(dir);
    if (!failures) std::cout << "session ok\n";
    return failures ? 1 : 0;
}
