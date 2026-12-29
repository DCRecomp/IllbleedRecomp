// SPDX-License-Identifier: MIT
#pragma once
// F5 in the game: starts and ends a diagnostic recording and says so on the
// screen. The notice is a small window over the game window, so it costs
// nothing per field and does not appear in the screenshot.
#include "ib/diagnostic_recording.hpp"
#include "ib/play_log.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace ib::app {

// Version of Windows, processor, memory, graphics card and driver, monitor and power.
native::ReportLines systemInfo();

class RecordingNotice {
public:
    // Where it stays over the picture and how it looks; the size of the text follows the window.
    struct Look {
        enum class Corner { TopLeft, TopRight, BottomRight } corner = Corner::TopLeft;
        int lines = 24; // lines of text that fit in the height of the picture
        BYTE opacity = 225;
        COLORREF color = RGB(245, 245, 245);
    };
    RecordingNotice() = default;
    explicit RecordingNotice(const Look& look) : look_(look) {}
    ~RecordingNotice();
    void attach(HWND game, HINSTANCE instance);
    // seconds = 0: until the next show() or hide().
    void show(const std::wstring& text, bool recording, double seconds = 0);
    void hide();
    // Until told otherwise, "" for none; may be called every field.
    void keep(const std::wstring& text);
    bool shown() const { return !text_.empty(); }
    void update(); // follows the game window and ends timed notices

private:
    static LRESULT CALLBACK proc(HWND window, UINT msg, WPARAM wParam, LPARAM lParam);
    void place();
    int height() const; // of a line of text
    Look look_;
    HWND game_ = nullptr, window_ = nullptr;
    std::wstring text_;
    bool recording_ = false, timed_ = false;
    RECT last_{};
    std::chrono::steady_clock::time_point until_;
};

class BugRecorder {
public:
    using Clock = std::chrono::steady_clock;
    // Counters of the machine at the end of a field.
    struct Counters {
        uint64_t field = 0, renders = 0, between = 0, underruns = 0, dropped = 0;
        double renderWaitSeconds = 0, renderSeconds = 0, soundSeconds = 0, cardSeconds = 0, copySeconds = 0;
        double audioQueueMs = 0;
        port::PadState pad;
    };

    BugRecorder(std::filesystem::path gameDir, bool portuguese);
    void attach(HWND game, HINSTANCE instance) { notice_.attach(game, instance); game_ = game; }
    port::DiscSource& meter(port::DiscSource& disc);
    // Settings, renderer and place in the game, asked when the report is written.
    void setDetails(std::function<native::ReportLines()> details) { details_ = std::move(details); }

    // Errors go to the report and, without private data, to the log of the session.
    void error(const std::string& text);
    void setLog(std::function<void(const std::string&)> log) { log_ = std::move(log); }
    // Where the time of the fields went since the last call, for the log.
    std::string period(double seconds) { return meter_.line(seconds); }
    // A short text over the game; never replaces the one of a recording.
    void notice(const std::wstring& text, double seconds) { if (!recording_.active()) notice_.show(text, false, seconds); }
    bool noticeShown() const { return notice_.shown(); }
    void endNotice() { if (!recording_.active()) notice_.hide(); }
    void toggle(const native::Picture& picture); // F5
    // Ends a recording in progress when the game closes or stops with an error.
    void finish(const native::Picture& picture);

    // The loop: begin() before the messages, then the ends of each part.
    void begin(const Counters& before);
    void emulating();
    void emulated();
    void presented();
    void slept(Clock::time_point deadline, const Counters& after, const native::Picture& picture);
    void paused(); // the menu is open: no field ran
    bool active() const { return recording_.active(); }

private:
    int64_t us(Clock::time_point t) const {
        return std::chrono::duration_cast<std::chrono::microseconds>(t - opened_).count();
    }
    std::wstring L(const wchar_t* pt, const wchar_t* en) const { return portuguese_ ? pt : en; }
    std::string clean(const std::string& text) const;
    void showProgress();

    std::filesystem::path dir_;
    bool portuguese_, afterPause_ = false;
    Clock::time_point opened_ = Clock::now(), begin_, emulating_, emulated_, presented_;
    std::unique_ptr<native::MeteredDisc> disc_;
    uint64_t discSectors_ = 0, discFailures_ = 0;
    int64_t discUs_ = 0;
    Counters before_;
    native::DiagnosticRecording recording_;
    native::ReportLines private_;
    std::function<native::ReportLines()> details_;
    std::function<void(const std::string&)> log_;
    native::PlayMeter meter_;
    RecordingNotice notice_;
    HWND game_ = nullptr;
    int64_t shownSecond_ = -1;
    struct Load { uint64_t idle = 0, all = 0, process = 0; } load_;
    static Load load();
};

} // namespace ib::app
