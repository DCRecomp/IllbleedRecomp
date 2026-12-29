// SPDX-License-Identifier: MIT
#pragma once
// Diagnostic recording started by the player (F5): the host time of each
// emulated field, the sound queue, the pad and where the game is, from a few
// seconds before the key until the key is pressed again. save() writes a folder
// for the player to send. Nothing leaves the PC, and the only game picture is
// the screenshot the caller passes.
#include "ib/port/port.hpp"

#include <cstdint>
#include <deque>
#include <filesystem>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace ib::native {

// Host times in microseconds. The parts do not overlap: emulation excludes the
// sound mix, the wait for the renderer and the disc.
struct FieldSample {
    int64_t startUs = 0; // since the game was opened
    uint64_t field = 0;
    int64_t emulationUs = 0, soundUs = 0, renderWaitUs = 0, discUs = 0, presentUs = 0, otherUs = 0;
    int64_t sleepUs = 0, oversleepUs = 0; // time given back, and time past the deadline
    int64_t renderUs = 0; // drawing beside the CPU; not part of the work
    int64_t cardUs = 0, copyUs = 0; // of it: the card drawing, and the picture coming back from the card
    uint32_t renders = 0, between = 0, sectors = 0, lastSector = 0;
    float audioQueueMs = 0;
    uint32_t underruns = 0, droppedFrames = 0; // in this field
    bool afterPause = false;                   // the menu was open before this field
    port::PadState pad;

    int64_t workUs() const { return emulationUs + soundUs + renderWaitUs + discUs + presentUs + otherUs; }
};

// "name: value" lines of the report (version, hardware, settings, place).
using ReportLines = std::vector<std::pair<std::string, std::string>>;

struct Picture { // RGBA rows (byte order R, G, B, A)
    std::span<const uint32_t> rgba;
    int width = 0, height = 0;
};

class DiagnosticRecording {
public:
    static constexpr int64_t kFieldUs = 16683;              // 59.94 Hz
    static constexpr int64_t kHistoryUs = 10'000'000;       // kept before the key
    static constexpr size_t kMaxFields = 10 * 60 * 60;      // about ten minutes
    static constexpr size_t kMaxEvents = 50;

    void add(const FieldSample& sample);
    // Errors and warnings; the last ones go into the report, recorded or not.
    void note(int64_t atUs, std::string text);

    void start(int64_t nowUs);
    void cancel();
    bool active() const { return active_; }
    bool full() const { return captured_.size() >= kMaxFields; }
    int64_t startedUs() const { return startedUs_; }
    const std::vector<FieldSample>& captured() const { return captured_; }

    std::string report(const ReportLines& context) const;
    std::string table() const;
    // Ends the recording and writes root\name\: relatorio.txt, quadros.tsv and
    // captura.bmp. The folder appears complete or not at all. Throws on failure.
    std::filesystem::path save(const std::filesystem::path& root, const std::string& name, const ReportLines& context,
                               const Picture& picture);

private:
    std::deque<FieldSample> history_;
    std::vector<FieldSample> captured_;
    std::deque<std::pair<int64_t, std::string>> events_;
    bool active_ = false;
    int64_t startedUs_ = 0;
};

// 24-bit BMP, reduced to at most 640 pixels wide.
bool writeBmp(const std::filesystem::path& file, const Picture& picture);

// Replaces each (non-empty) `from`, whatever the case and the slash, and the
// user folder of any "X:\Users\NAME" path.
std::string hidePrivate(std::string text, const ReportLines& replacements);

// Disc provider that measures the reads of the one below it.
class MeteredDisc final : public port::DiscSource {
public:
    explicit MeteredDisc(port::DiscSource& below) : below_(below) {}
    std::vector<port::DiscTrack> tracks() const override { return below_.tracks(); }
    std::string describe() const override { return below_.describe(); }
    port::SectorRead read(uint32_t fad, uint32_t count, std::span<uint8_t> out) override;

    uint64_t sectors = 0, failures = 0;
    int64_t microseconds = 0;
    uint32_t lastSector = 0;

private:
    port::DiscSource& below_;
};

} // namespace ib::native
