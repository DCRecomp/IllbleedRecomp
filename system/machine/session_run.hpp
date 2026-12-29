// SPDX-License-Identifier: MIT
#pragma once
// Recording and replay of a play session (IB16.0) over the machine: the digest
// of the game's state in each field, when the card goes to its file, and the
// headless replay that compares a second run field by field.
#include "ib/port/providers.hpp"
#include "ib/port/session.hpp"
#include "system/machine/coverage.hpp"
#include "system/machine/hybrid_machine.hpp"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ib::boot {

// Runs the game to the next field: one turn of the window's loop, and what a recording calls a
// field. One long step can cross several fields of the display (it happens while the game
// starts), so who records, plays and replays must count with this function.
void runField(HybridMachine& m);

// Digest of the game after a field: the controller polls of the field, the time, the processor's
// registers and a sixtieth of the main and sound memories (all of it each second). VRAM stays
// out: its pictures come from the renderer in use. A game that read them back would differ in
// the replay, which draws nothing.
class FieldDigest {
public:
    void poll(const port::PadState& state);
    uint32_t field(const HybridMachine& m);

private:
    uint64_t polls_ = 0, fields_ = 0, input_ = 0;
};

// The card goes to its file once the game has stopped writing for a second.
class CardSaver {
public:
    // Call once per field. True: save now; clear card.dirty when the file was written.
    bool field(const VmuDevice& card) {
        if (card.blockWrites != writes_) { writes_ = card.blockWrites; quiet_ = 0; return false; }
        return card.dirty && ++quiet_ >= 60;
    }

private:
    uint64_t writes_ = 0, quiet_ = 0;
};

// CRC-32 of what names the disc: its tracks, the boot sectors and the volume descriptor.
uint32_t discIdentity(port::DiscSource& disc);

// The machine's side of a recording: header at power-on, then every poll, field and save.
class SessionRecorder {
public:
    // `language` and `texts`: SessionHeader, when the disc has the texts of a pack.
    SessionRecorder(const std::filesystem::path& file, const std::string& version, uint32_t clock,
                    const HybridMachine::Inputs& in, const HybridMachine& m, const VmuDevice& card,
                    const std::string& language = {}, uint32_t texts = 0);
    void poll(const port::PadState& state) { digest_.poll(state); writer_.poll(state); }
    void field(const HybridMachine& m) { writer_.field(digest_.field(m)); }
    // Before the card file is written: the recording never knows less than the file.
    void save(const VmuDevice& card);
    void mark(const std::string& text) { writer_.mark(text); }
    void end(port::SessionEnd reason, const VmuDevice& card, const HybridMachine& m, const std::string& text = {});
    uint64_t fields() const { return writer_.fields(); }

private:
    FieldDigest digest_;
    port::SessionWriter writer_;
    uint32_t saved_ = 0;
    bool anySave_ = false;
};

struct ReplayResult {
    bool same = false;
    uint64_t fields = 0, polls = 0; // that matched
    // The first difference: its field and the polls made until the end of that field.
    uint64_t field = 0, pollAt = 0;
    std::string what;               // empty when same
    std::string error;              // the error that stopped the session, when it had one and it happened again
    std::optional<Coverage> coverage; // what it went through, when asked for and the whole session was the same
};
struct ReplayOptions {
    // Renderer of the replay; none: nothing is drawn, which the game cannot notice.
    native::render::Backend* backend = nullptr;
    std::function<void(uint64_t field, uint64_t of)> progress; // each 60 fields; what it throws ends the replay
    std::function<void(uint64_t field, HybridMachine& m, VmuDevice& card)> beforeField; // tests: what no route does
    bool coverage = false;
};
// A recording being played again, one field at a time: without a window, or with one that shows it
// (IB16.2). `in` brings the disc and the compiled code; the flash and the card are the starting ones
// of the recording. `session` must live as long as this object.
class SessionReplay {
public:
    SessionReplay(HybridMachine::Inputs in, const port::Session& session, const std::vector<uint8_t>& flash,
                  const std::vector<uint8_t>& card, const ReplayOptions& options = {});
    // Plays the next recorded field; false when there was none, or when it was not the recorded one.
    bool step();
    HybridMachine& machine() { return m_; }
    const ReplayResult& result() const { return r_; } // `same` only after the last field
    const port::PadState& pad() const { return state_; }

private:
    bool differs(std::string what);
    bool last();
    static HybridMachine::Inputs prepared(HybridMachine::Inputs in, const port::Session& session, const std::vector<uint8_t>& flash,
                                          const std::vector<uint8_t>& card, const port::Clock& clock, CoverageRecorder* coverage);
    const port::Session& session_;
    ReplayOptions options_;
    port::FixedClock clock_;
    VmuDevice card_;
    std::unique_ptr<CoverageRecorder> coverage_; // before the machine, which reads the disc through it
    HybridMachine m_;
    port::PadState state_;
    port::FunctionPad pad_;
    FieldDigest digest_;
    CardSaver saver_;
    uint64_t polls_ = 0;
    size_t next_ = 0, saves_ = 0;
    std::optional<uint32_t> saved_;
    ReplayResult r_;
    bool over_ = false;
};
// Plays the whole session again without a window, as fast as it goes.
ReplayResult replaySession(HybridMachine::Inputs in, const port::Session& session, const std::vector<uint8_t>& flash,
                           const std::vector<uint8_t>& card, const ReplayOptions& options = {});

} // namespace ib::boot
