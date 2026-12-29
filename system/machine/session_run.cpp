// SPDX-License-Identifier: MIT
#include "session_run.hpp"

#include "ib/save_store.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>

namespace ib::boot {
namespace {
constexpr uint64_t kMix = 0x9e3779b97f4a7c15ull;
uint64_t mix(uint64_t h, uint64_t v) {
    h = (h ^ v) * kMix;
    return h ^ (h >> 32);
}
// Four lanes, so the digest costs a few hundredths of a millisecond per field. n is a multiple of 32.
uint64_t digest(uint64_t seed, const uint8_t* p, size_t n) {
    std::array<uint64_t, 4> h{seed, seed + 1, seed + 2, seed + 3};
    for (size_t i = 0; i < n; i += 32)
        for (size_t k = 0; k < 4; ++k) {
            uint64_t v;
            std::memcpy(&v, p + i + 8 * k, 8);
            h[k] = mix(h[k], v);
        }
    return mix(mix(mix(h[0], h[1]), h[2]), h[3]);
}
// The part of a memory that belongs to this field: all of it in 60 fields.
uint64_t slice(uint64_t seed, const std::vector<uint8_t>& memory, uint64_t field) {
    const size_t part = (memory.size() / 60 + 32) & ~size_t(31);
    const size_t first = std::min(memory.size(), size_t(field % 60) * part);
    return digest(seed, memory.data() + first, std::min(part, memory.size() - first));
}

// Answers every render without drawing.
struct NoPicture final : native::render::Backend {
    const char* name() const override { return "none"; }
    bool render(const native::render::RenderList& l, std::vector<uint32_t>& p) override {
        p.assign(size_t(l.frame.width) * l.frame.height, 0xff000000u);
        return true;
    }
};
}

void runField(HybridMachine& m) {
    for (const uint64_t target = m.bus.fields + 1; m.bus.fields < target;) m.step();
}

void FieldDigest::poll(const port::PadState& s) {
    ++polls_;
    input_ = mix(input_, uint64_t(s.buttons) | uint64_t(s.stickX) << 16 | uint64_t(s.stickY) << 24 | uint64_t(s.triggerL) << 32 |
                             uint64_t(s.triggerR) << 40);
}

uint32_t FieldDigest::field(const HybridMachine& m) {
    uint64_t h = mix(input_, polls_);
    h = mix(h, m.bus.cycles());
    h = mix(h, m.aica.samples);
    const auto& s = m.state;
    for (const auto* bank : {s.r, s.fr, s.xf}) for (unsigned i = 0; i < 16; ++i) h = mix(h, bank[i]);
    for (uint32_t v : s.rbank) h = mix(h, v);
    for (uint32_t v : {s.pc, s.pr, s.sr, s.fpscr, s.gbr, s.ssr, s.spc, s.vbr, s.mach, s.macl, s.fpul}) h = mix(h, v);
    h = slice(h, m.bus.ram, fields_);
    h = slice(h, m.bus.soundRam, fields_);
    ++fields_;
    input_ = 0;
    return uint32_t(h ^ (h >> 32));
}

uint32_t discIdentity(port::DiscSource& disc) {
    std::vector<uint8_t> data;
    uint32_t first = 0;
    for (const auto& t : disc.tracks()) {
        for (uint32_t v : {t.number, t.fad, uint32_t(t.data)}) for (int b = 0; b < 4; ++b) data.push_back(uint8_t(v >> (8 * b)));
        if (t.data && t.fad >= 45000 && (!first || t.fad < first)) first = t.fad;
    }
    if (!first) throw std::runtime_error("the disc has no game track");
    const size_t at = data.size();
    data.resize(at + 17 * 2048);
    if (disc.read(first, 17, std::span(data).subspan(at)).status != port::ReadStatus::Ok) throw std::runtime_error("cannot read the start of the disc");
    return native::crc32(data);
}

SessionRecorder::SessionRecorder(const std::filesystem::path& file, const std::string& version, uint32_t clock,
                                 const HybridMachine::Inputs& in, const HybridMachine& m, const VmuDevice& card,
                                 const std::string& language, uint32_t texts)
    : writer_(file, {version, clock, in.blockCycles, in.idleCycles, discIdentity(*in.disc), native::crc32(m.firmware.flash()),
                     native::crc32(card.flash), language, texts}) {}

void SessionRecorder::save(const VmuDevice& card) {
    const uint32_t crc = native::crc32(card.flash);
    if (anySave_ && crc == saved_) return; // a file that could not be written is tried again each field
    anySave_ = true;
    writer_.save(saved_ = crc);
}

void SessionRecorder::end(port::SessionEnd reason, const VmuDevice& card, const HybridMachine& m, const std::string& text) {
    writer_.end(reason, native::crc32(card.flash), native::crc32(m.firmware.flash()), text);
}

HybridMachine::Inputs SessionReplay::prepared(HybridMachine::Inputs in, const port::Session& session, const std::vector<uint8_t>& flash,
                                              const std::vector<uint8_t>& card, const port::Clock& clock, CoverageRecorder* coverage) {
    const auto& h = session.header;
    if (card.size() != VmuDevice::kSize) throw std::runtime_error("the starting card is missing");
    if (native::crc32(flash) != h.flash || native::crc32(card) != h.card)
        throw std::runtime_error("the starting saves are not the ones of this recording");
    if (discIdentity(*in.disc) != h.disc) throw std::runtime_error("the recording was made with another disc");
    if (in.blockCycles != h.blockCycles || in.idleCycles != h.idleCycles)
        throw std::runtime_error("this version runs the game at another pace than the one that recorded");
    if (coverage) in.disc = coverage;
    in.clock = &clock;
    in.flash.clear();
    in.flashImage = flash;
    return in;
}

SessionReplay::SessionReplay(HybridMachine::Inputs in, const port::Session& session, const std::vector<uint8_t>& flash,
                             const std::vector<uint8_t>& card, const ReplayOptions& options)
    : session_(session), options_(options), clock_(session.header.clock),
      coverage_(options.coverage ? std::make_unique<CoverageRecorder>(*in.disc) : nullptr),
      m_(prepared(std::move(in), session, flash, card, clock_, coverage_.get())),
      pad_([this] {
          const auto& inputs = session_.inputs;
          for (++polls_; next_ < inputs.size() && inputs[next_].poll <= polls_; ++next_) state_ = inputs[next_].state;
          digest_.poll(state_);
          return state_;
      }) {
    static NoPicture nothing; // keeps no state
    card_.flash = card;
    m_.bus.vmu = &card_;
    m_.bus.renderBackend = options_.backend ? options_.backend : &nothing;
    m_.bus.pad = &pad_;
    if (coverage_) coverage_->attach(m_);
}

bool SessionReplay::differs(std::string what) {
    r_.field = r_.fields + 1;
    r_.pollAt = polls_;
    r_.what = std::move(what);
    over_ = true;
    return false;
}

bool SessionReplay::step() {
    if (over_) return false;
    if (r_.fields == session_.digests.size()) return last();
    if (options_.beforeField) options_.beforeField(r_.fields + 1, m_, card_);
    try { runField(m_); }
    catch (const legacy::ReturnToConsole&) { return differs("the game asked to leave"); }
    catch (const std::exception& error) { return differs("the game stopped: " + m_.describe(error)); }
    if (coverage_) coverage_->field(m_);
    if (digest_.field(m_) != session_.digests[r_.fields]) return differs("the state of the game is not the recorded one");
    const bool recorded = saves_ < session_.saves.size() && session_.saves[saves_].field == r_.fields + 1;
    bool written = false;
    if (saver_.field(card_)) {
        card_.dirty = false;
        const uint32_t crc = native::crc32(card_.flash);
        if (!saved_ || crc != *saved_) {
            saved_ = crc;
            written = true;
            if (recorded && session_.saves[saves_].card != crc) return differs("the memory card is not the recorded one");
        }
    }
    // The last field of an interrupted session may have ended before its save was noted.
    if (written != recorded && (session_.end || r_.fields + 1 < session_.digests.size()))
        return differs(written ? "the card was saved here, and not in the recording" : "the recording saved the card here");
    saves_ += recorded;
    ++r_.fields;
    r_.polls = polls_;
    if (options_.progress && r_.fields % 60 == 0) options_.progress(r_.fields, session_.digests.size());
    return true;
}

bool SessionReplay::last() {
    if (session_.end) {
        const auto& end = *session_.end;
        if (end.reason != port::SessionEnd::Closed) { // it ended inside the next field
            std::string how;
            try { runField(m_); }
            catch (const legacy::ReturnToConsole&) { how = "jogo"; }
            catch (const std::exception& error) { how = "erro"; r_.error = m_.describe(error); }
            if (how != (end.reason == port::SessionEnd::GameExit ? "jogo" : "erro")) return differs("the recorded end did not happen: " + end.text);
        }
        if (polls_ != end.polls) return differs("the number of controller reads is not the recorded one");
        if (native::crc32(card_.flash) != end.card) return differs("the final memory card is not the recorded one");
        if (native::crc32(m_.firmware.flash()) != end.flash) return differs("the final flash is not the recorded one");
        r_.polls = polls_;
    }
    if (coverage_) r_.coverage = coverage_->result(m_);
    r_.same = over_ = true;
    return false;
}

ReplayResult replaySession(HybridMachine::Inputs in, const port::Session& session, const std::vector<uint8_t>& flash,
                           const std::vector<uint8_t>& card, const ReplayOptions& options) {
    SessionReplay replay(std::move(in), session, flash, card, options);
    while (replay.step()) {}
    return replay.result();
}

} // namespace ib::boot
