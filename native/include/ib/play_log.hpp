// SPDX-License-Identifier: MIT
#pragma once
// logs\illbleed.log: what the game ran with and how fast it was, for a player
// who says that it is slow. One header when the game opens, then a line every
// few seconds. No window or graphics code here, and nothing leaves the PC.
#include "ib/diagnostic_recording.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>

namespace ib::native {

// Why the card could not draw (or show) the picture with Vulkan.
enum class VulkanProblem {
    None,
    NoDriver,    // no vulkan-1.dll
    OldDriver,   // a function of Vulkan 1.3 is missing in it
    NoInstance,  // the driver did not start
    NoCard,      // no card with Vulkan 1.3
    NoDevice,    // the card refused to open
    NoResources, // the card opened, but not all that the drawing needs
    NoMemory,    // a picture could not be prepared
    CardLost,    // the driver stopped or restarted
    NoAnswer,    // the card did not finish the picture in time
};
struct ProblemText {
    const char* log;           // Portuguese without accents, as the rest of the log
    const wchar_t* portuguese; // on the screen
    const wchar_t* english;
};
ProblemText problemText(VulkanProblem problem);

// The notice on the screen when the drawing is done by software against the player's choice.
std::wstring softwareNotice(VulkanProblem problem, bool portuguese);

// Drawing by software without being asked: one picture alone is only counted, a run of them is what makes the
// game slow. True once, when the run is long enough to tell the player.
class SoftwareFall {
public:
    static constexpr unsigned kRun = 30;
    bool add(bool software) {
        run_ = software ? run_ + 1 : 0;
        if (told_ || run_ < kRun) return false;
        return told_ = true;
    }

private:
    unsigned run_ = 0;
    bool told_ = false;
};

// The compiler that made this program, which is the one that made the game's code on this PC.
std::string compilerText();

// Keeps the log of the session before this one as `previous`. False when it could not be moved (another copy of
// the game has it open): the caller then adds to `file` instead of emptying it.
bool keepPreviousLog(const std::filesystem::path& file, const std::filesystem::path& previous);

// Which fields show their picture. A monitor, or a limit in the driver, can give less than 60 pictures a second, and
// then each picture waits its turn. The game must not wait with it: when it is late because of that wait, it goes on
// without showing one picture. Late for another reason (a slow PC), it shows them all, as it always did.
class DisplayPace {
public:
    using Time = std::chrono::nanoseconds;
    static constexpr Time kWait = std::chrono::milliseconds(3); // a longer one is a wait for the monitor
    static constexpr unsigned kMost = 3;                        // pictures left out in a row
    // left: the time until the field must be on the screen.
    bool show(Time left) {
        if (left >= Time::zero() || wait_ < kWait || run_ >= kMost) {
            run_ = 0;
            return true;
        }
        ++run_;
        ++skipped_;
        return false;
    }
    void waited(Time wait) { wait_ = wait; } // of the picture just shown
    uint64_t skipped() const { return skipped_; }

private:
    Time wait_{};
    unsigned run_ = 0;
    uint64_t skipped_ = 0;
};

// Whether this PC keeps up with the pictures between two of the game (IB17.6). They must never slow the game down: when
// the fields fall behind because of them, they stop, and the game is the one without the option (30 pictures a second in
// those scenes, at the right speed). They come back after a while, and each time that they fail soon after it the while
// doubles.
class BetweenPace {
public:
    using Time = std::chrono::nanoseconds;
    static constexpr Time kLate = std::chrono::milliseconds(17);    // behind by the waits for the drawing
    static constexpr Time kVeryLate = std::chrono::milliseconds(50); // behind in all, whatever the cause
    static constexpr Time kPause = std::chrono::seconds(2), kLongest = std::chrono::seconds(64), kCalm = std::chrono::seconds(60);
    // After each field. work: what it took, without the wait for the monitor; waited: the part of it that was a wait for
    // the drawing; period: how long it lasts in the game. False: no picture in between in the next field.
    bool field(Time work, Time waited, Time period) {
        const Time real = std::max(work, period);
        if (left_ > Time::zero()) {
            left_ -= real;
            return on();
        }
        calm_ += real;
        if (calm_ >= kCalm) next_ = kPause;
        late_ = std::max(Time::zero(), late_ + work - period);
        without_ = std::max(Time::zero(), without_ + work - waited - period);
        if (late_ - without_ <= kLate && late_ <= kVeryLate) return true;
        ++pauses_;
        left_ = next_;
        next_ = std::min(2 * next_, kLongest);
        late_ = without_ = calm_ = Time::zero();
        return false;
    }
    bool on() const { return left_ <= Time::zero(); }
    void restart() { *this = BetweenPace(pauses_); } // the player changed the settings
    uint64_t pauses() const { return pauses_; }
    BetweenPace() = default;

private:
    explicit BetweenPace(uint64_t pauses) : pauses_(pauses) {}
    Time late_{}, without_{}, left_{}, calm_{}, next_ = kPause;
    uint64_t pauses_ = 0;
};

// Where the time went since the last line.
class PlayMeter {
public:
    void add(const FieldSample& sample);
    // " name=value" for each number, in milliseconds per field or per picture; starts again after it.
    std::string line(double seconds);

private:
    uint64_t fields_ = 0, slow_ = 0, pictures_ = 0, between_ = 0;
    int64_t slowest_ = 0;
    bool menu_ = false;
    FieldSample sum_;
};

} // namespace ib::native
