// SPDX-License-Identifier: MIT
#pragma once
// Recording and replay of a play session (IB16.0) over the machine: the digest
// of the game's state in each field, when the card goes to its file, and the
// headless replay that compares a second run field by field.
#include "ib/port/session.hpp"
#include "system/machine/hybrid_machine.hpp"

#include <functional>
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
    SessionRecorder(const std::filesystem::path& file, const std::string& version, uint32_t clock,
                    const HybridMachine::Inputs& in, const HybridMachine& m, const VmuDevice& card);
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
};
struct ReplayOptions {
    // Renderer of the replay; none: nothing is drawn, which the game cannot notice.
    native::render::Backend* backend = nullptr;
    std::function<void(uint64_t field, uint64_t of)> progress; // each 60 fields; what it throws ends the replay
    std::function<void(uint64_t field, VmuDevice& card)> beforeField; // tests: a card write no route makes
};
// Plays the session again without a window, as fast as it goes. `in` brings the disc and the
// compiled code; the flash and the card are the starting ones of the recording.
ReplayResult replaySession(HybridMachine::Inputs in, const port::Session& session, const std::vector<uint8_t>& flash,
                           const std::vector<uint8_t>& card, const ReplayOptions& options = {});

} // namespace ib::boot
