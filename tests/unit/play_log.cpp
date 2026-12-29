// SPDX-License-Identifier: MIT
// The log of the session (logs\illbleed.log): the numbers of a line (computed by hand), the log of the session
// before, when the player is told that the drawing went to software, and the words used for it.
#include "ib/play_log.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <string>

using namespace ib::native;
namespace fs = std::filesystem;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; }
}
bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }
void write(const fs::path& file, const std::string& text) { std::ofstream(file, std::ios::trunc) << text; }
std::string read(const fs::path& file) {
    std::ifstream in(file);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void testMeter() {
    PlayMeter meter;
    FieldSample a; // 10 ms of work and one picture: 4 ms of drawing, 3 by the card and 0.5 to bring it back
    a.emulationUs = 7000; a.soundUs = 2000; a.presentUs = 1000;
    a.renders = 1; a.between = 1; a.renderUs = 4000; a.cardUs = 3000; a.copyUs = 500;
    FieldSample b; // 20 ms: past the 16.68 of a field
    b.emulationUs = 9000; b.soundUs = 2000; b.renderWaitUs = 4000; b.discUs = 2000; b.presentUs = 1000; b.otherUs = 2000;
    b.afterPause = true;
    meter.add(a);
    meter.add(b);
    const std::string line = meter.line(0.5);
    check(line == " pictures_per_s=2.0 between_per_s=2.0 work_ms=15.00 slowest_ms=20.00 slow_fields=1/2 emulation_ms=8.00 sound_ms=2.00 wait_drawing_ms=2.00"
                  " disc_ms=1.00 display_ms=1.00 other_ms=1.00 drawing_ms=4.00 card_ms=3.00 copy_ms=0.50 menu=1", "the numbers of a line:" + line);
    const std::string empty = meter.line(5);
    check(has(empty, "pictures_per_s=0.0 between_per_s=0.0 work_ms=0.00 slowest_ms=0.00 slow_fields=0/0") && has(empty, "menu=0"), "each line starts again");
    check(has(meter.line(0), "pictures_per_s=0.0"), "no time, no division by it");
}

void testPrevious(const fs::path& root) {
    const fs::path now = root / "illbleed.log", before = root / "illbleed-anterior.log";
    check(keepPreviousLog(now, before) && !fs::exists(before), "the first session has nothing to keep");
    write(now, "sessao 1");
    check(keepPreviousLog(now, before) && !fs::exists(now) && read(before) == "sessao 1", "the session before is kept");
    write(now, "sessao 2");
    check(keepPreviousLog(now, before) && read(before) == "sessao 2", "only the last one is kept");
#ifdef _WIN32
    std::ofstream open(now); // another copy of the game is running
    open << "sessao 3" << std::flush;
    check(!keepPreviousLog(now, before) && read(before) == "sessao 2" && read(now) == "sessao 3", "a log in use stays where it is");
#endif
}

void testFall() {
    SoftwareFall fall;
    bool told = false;
    for (unsigned i = 0; i < 10 * SoftwareFall::kRun; ++i) told = fall.add(i % SoftwareFall::kRun != 0) || told;
    check(!told, "pictures now and then, or a run that ends, are not told");
    fall.add(false);
    for (unsigned i = 1; i < SoftwareFall::kRun; ++i) check(!fall.add(true), "not before the run is long enough");
    check(fall.add(true), "a long run is told");
    for (unsigned i = 0; i < 3 * SoftwareFall::kRun; ++i) check(!fall.add(i != 5), "and only once");
}

void testWords() {
    std::set<std::string> logs;
    std::set<std::wstring> screens;
    for (int i = 1; i <= int(VulkanProblem::NoAnswer); ++i) {
        const auto problem = VulkanProblem(i);
        const auto text = problemText(problem);
        logs.insert(text.log);
        check(std::string(text.log).find_first_not_of(" ()-.,0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ") == std::string::npos,
              "plain letters in the log");
        for (const bool portuguese : {true, false}) {
            const std::wstring notice = softwareNotice(problem, portuguese);
            const std::wstring why = portuguese ? text.portuguese : text.english;
            check(!why.empty() && notice.find(why) != std::wstring::npos, "the notice says why");
            screens.insert(notice);
        }
    }
    check(logs.size() == size_t(VulkanProblem::NoAnswer), "each problem has its own words in the log");
    check(screens.size() == 2 * size_t(VulkanProblem::NoAnswer), "and on the screen, in both languages");
    const std::string compiler = compilerText();
#if defined(__clang__)
    check(has(compiler, "Clang "), compiler);
#elif defined(_MSC_VER)
    check(has(compiler, "Visual Studio"), compiler);
#endif
    check(!compiler.empty() && compiler != "desconhecido", "the compiler has a name");
}
// Ten seconds of the game's loop against a monitor that takes a picture only every `cap`. Returns the real seconds and the
// pictures shown. `every` is the loop before the change: each field waits for its picture.
struct Played { double seconds; int shown; };
Played play(double work, double cap, bool every = false) {
    using Ms = std::chrono::duration<double, std::milli>;
    const auto time = [](double ms) { return std::chrono::duration_cast<DisplayPace::Time>(Ms(ms)); };
    DisplayPace pace;
    double now = 0, deadline = 0, last = -1000;
    int shown = 0;
    for (int field = 0; field < 600; ++field) {
        const double period = 1000.0 / 60;
        now += work;
        if (pace.show(time(deadline + period - now)) || every) {
            const double wait = std::max(0.0, last + cap - now);
            now += wait;
            last = now;
            pace.waited(time(wait));
            ++shown;
        }
        deadline += period;
        if (deadline > now) now = deadline;
        else if (now - deadline > 100) deadline = now;
    }
    return {now / 1000, shown};
}
void testPace() {
    check(play(5, 33.3, true).seconds > 19, "before: 30 pictures a second make the game run at half its speed");
    for (const double cap : {0.0, 13.3, 16.9, 20.0, 33.3, 50.0}) {
        const auto p = play(5, cap);
        const int most = int(std::min(600.0, 10000 / std::max(cap, 1.0)));
        check(p.seconds < 10.1, "the game keeps its speed with a picture every " + std::to_string(cap) + " ms");
        check(p.shown >= most * 9 / 10 && p.shown >= 150, "and shows " + std::to_string(p.shown) + " of " + std::to_string(most) + " pictures");
    }
    check(play(5, 0).shown == 600, "nothing is left out without a wait");
    check(play(5, 13.3).shown == 600, "nor with a monitor of 75 pictures a second");
    check(play(25, 0).shown == 600, "nor on a slow PC");
    check(play(25, 13.3).shown == 600, "nor on a slow PC with VSync");
}
// The game's loop in a scene of 30 pictures a second, with or without the pictures in between, on a PC that needs `work`
// for the game in each field and `drawing` for one picture beside it. Fields are 1000/60 ms.
struct Smooth { double seconds; int between; uint64_t pauses; };
enum class Option { Off, Always, Paced };
Smooth smooth(double work, double drawing, Option option, double seconds = 60, double hitchEvery = 0) {
    using Ms = std::chrono::duration<double, std::milli>;
    const auto time = [](double ms) { return std::chrono::duration_cast<BetweenPace::Time>(Ms(ms)); };
    constexpr double period = 1000.0 / 60;
    BetweenPace pace;
    double now = 0, deadline = 0, ready = 0;
    bool on = option != Option::Off;
    int between = 0;
    const int fields = int(seconds * 60);
    for (int field = 0; field < fields; ++field) {
        const double start = now;
        double waited = 0;
        // A new picture starts in even fields. With the option the next field waits for it; without it, the one after.
        if (field % 2 || !on) waited = std::max(0.0, ready - now - (on || field % 2 == 0 ? 0 : period));
        now += waited + work;
        if (hitchEvery > 0 && field % int(hitchEvery * 60) == 7) now += 40; // a disc read, for example
        if (field % 2 == 0) {
            ready = now + drawing * (on ? 2 : 1);
            between += on;
        }
        if (option == Option::Paced) on = pace.field(time(now - start), time(waited), time(period));
        deadline += period;
        if (deadline > now) now = deadline;
        else if (now - deadline > 100) deadline = now;
    }
    return {now / 1000, between, pace.pauses()};
}
void testBetween() {
    // A PC with time for both: every picture in between, and none left out for a hitch now and then.
    const auto good = smooth(6, 4, Option::Paced);
    check(good.seconds < 60.1 && good.between == 1800 && good.pauses == 0, "a PC that keeps up has them all: " + std::to_string(good.between));
    const auto hitch = smooth(6, 4, Option::Paced, 60, 5);
    check(hitch.between == 1800 && hitch.pauses == 0, "a hitch of 40 ms does not stop them");
    // One whose card, or drawing by software, is only fast enough for the game's own pictures.
    for (const double drawing : {17.0, 20.0, 26.0}) {
        const std::string of = " with " + std::to_string(drawing) + " ms for a picture";
        check(smooth(6, drawing, Option::Off).seconds < 60.1, "without the option the game has its speed" + of);
        check(smooth(6, drawing, Option::Always).seconds > 63, "before: the option makes it slow" + of);
        const auto paced = smooth(6, drawing, Option::Paced);
        check(paced.seconds < 60.2, "the game keeps its speed with it: " + std::to_string(paced.seconds) + of);
        check(paced.pauses >= 2 && paced.pauses <= 6 && paced.between < 300, "the tries get rare: " + std::to_string(paced.pauses) + of);
    }
    // One that is slow without the option too: it does not get worse for long.
    const double alone = smooth(20, 10, Option::Off).seconds, paced = smooth(20, 10, Option::Paced).seconds;
    check(paced < alone * 1.02, "a PC that is slow by itself is not slower: " + std::to_string(alone) + ", " + std::to_string(paced));
    // They come back when the heavy part is over, and the wait starts short again after a calm minute.
    BetweenPace pace;
    using namespace std::chrono_literals;
    const BetweenPace::Time period = 16683us;
    const auto heavy = [&] { int fields = 0; while (pace.field(24ms, 14ms, period)) ++fields; return fields; };
    const auto pause = [&] { int fields = 1; while (!pace.field(6ms, 0ms, period)) ++fields; return fields; };
    check(heavy() < 6, "they stop within a few fields");
    check(pause() == 120, "for two seconds");
    heavy();
    check(pause() == 240, "then for four");
    for (int i = 0; i < 3600; ++i) check(pace.field(6ms, 0ms, period), "a calm minute");
    heavy();
    check(pause() == 120, "and for two again after it");
    heavy();
    pace.restart();
    check(pace.on() && pace.pauses() == 4, "a change of the settings tries again at once");
}
} // namespace

int main() {
    const fs::path root = "play-log-test";
    fs::remove_all(root);
    fs::create_directories(root);
    testMeter();
    testPrevious(root);
    testFall();
    testWords();
    testPace();
    testBetween();
    fs::remove_all(root);
    if (!failures) std::cout << "play log ok\n";
    return failures ? 1 : 0;
}
