// SPDX-License-Identifier: MIT
// The sign that puts the version on the screen (mainMenuIn), in the real game from the user's disc. Two routes: the
// menu and then OPTIONS, and the menu and then a new game with its movies up to the park. The sign must be there in the
// title and the menu and nowhere else, and the game must be the same, field by field, with and without the reading.
#include "compiled_inputs.hpp"
#include "ib/port/providers.hpp"
#include "ib/port/session.hpp"
#include "ib/version_notice.hpp"
#include "legacy/disc/gdi_disc.hpp"
#include "system/machine/session_run.hpp"

#include <algorithm>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct NoPicture final : ib::native::render::Backend {
    const char* name() const override { return "none"; }
    bool render(const ib::native::render::RenderList& l, std::vector<uint32_t>& p) override {
        p.assign(size_t(l.frame.width) * l.frame.height, 0xff000000u);
        return true;
    }
};
struct Result {
    std::vector<uint32_t> digests; // of each field
    std::vector<std::pair<uint64_t, uint64_t>> menus; // from the read, to the read
    bool inOptions = false; // the sign while the OPTIONS screen was open
    bool options = false;   // the OPTIONS screen was open
};
Result play(const char* gdi, const ib::port::InputRoute& route, uint64_t reads, bool look) {
    ib::legacy::GdiDisc disc(gdi);
    ib::boot::HybridMachine::Inputs in;
    in.disc = &disc;
    const ib::port::FixedClock clock(2'400'000'000u);
    in.clock = &clock;
    in = withCompiledCode(in);
    NoPicture none;
    ib::boot::HybridMachine m(in);
    m.bus.renderBackend = &none;
    ib::boot::FieldDigest digest;
    uint64_t made = 0;
    ib::port::FunctionPad pad([&] {
        const auto s = route.at(uint32_t(++made));
        digest.poll(s);
        return s;
    });
    m.bus.pad = &pad;
    Result r;
    bool on = false;
    while (made < reads) {
        try { ib::boot::runField(m); } catch (const std::exception& e) { throw std::runtime_error(m.describe(e)); }
        if (look) { // where the game does it: after each field
            const bool now = ib::native::mainMenuIn(m.bus.ram), options = m.bus.ram[0x1a41ec] == 29;
            if (now && !on) r.menus.push_back({made, made});
            if (now) r.menus.back().second = made;
            on = now;
            r.options |= options;
            r.inOptions |= options && now;
        }
        r.digests.push_back(digest.field(m));
    }
    return r;
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "usage: version_menu OPTIONS_ROUTE NEW_GAME_ROUTE GDI\n";
        return 2;
    }
    try {
        int failures = 0;
        const auto check = [&](bool ok, const std::string& what) {
            std::cout << (ok ? "ok      " : "FAILED  ") << what << std::endl;
            failures += !ok;
        };
        const auto options = ib::port::readRoute(argv[1]), game = ib::port::readRoute(argv[2]);
        const auto run = [&](const ib::port::InputRoute& route, uint64_t reads, bool look) {
            return std::async(std::launch::async, [&route, reads, look, gdi = argv[3]] { return play(gdi, route, reads, look); });
        };
        auto a = run(options, options.end, true), b = run(options, options.end, false), c = run(game, 2400, true), d = run(game, 2400, false);
        const Result toOptions = a.get(), optionsAlone = b.get(), toGame = c.get(), gameAlone = d.get();
        const auto where = [](const Result& r) {
            std::string text;
            for (const auto& [from, to] : r.menus) text += " " + std::to_string(from) + "-" + std::to_string(to);
            return text;
        };
        // Start at 632 opens the menu; A at 860 chooses OPTIONS and the route stays there up to its end.
        check(toOptions.menus.size() == 1 && toOptions.menus[0].first > 424 && toOptions.menus[0].first < 660 && toOptions.menus[0].second >= 858 &&
                  toOptions.menus[0].second < 880, "the title and the menu, once, until OPTIONS is chosen:" + where(toOptions));
        check(toOptions.options && !toOptions.inOptions, "not in the OPTIONS screen");
        check(toGame.menus.size() == 1 && toGame.menus[0].second < 900, "a new game: not in the movies nor in play:" + where(toGame));
        check(toOptions.digests == optionsAlone.digests, "the same game with and without the reading, " + std::to_string(toOptions.digests.size()) + " fields (OPTIONS)");
        check(toGame.digests == gameAlone.digests, "the same game with and without the reading, " + std::to_string(toGame.digests.size()) + " fields (new game)");
        check(toGame.digests != toOptions.digests, "and the two routes are different games (negative case)");
        std::cout << (failures ? "FAILED\n" : "version menu ok\n");
        return failures ? 1 : 0;
    } catch (const std::exception& e) {
        std::cerr << "FAILED: " << e.what() << '\n';
        return 1;
    }
}
