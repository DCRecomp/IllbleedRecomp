// SPDX-License-Identifier: MIT
#include "session_run.hpp"

#include "ib/port/providers.hpp"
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
                                 const HybridMachine::Inputs& in, const HybridMachine& m, const VmuDevice& card)
    : writer_(file, {version, clock, in.blockCycles, in.idleCycles, discIdentity(*in.disc), native::crc32(m.firmware.flash()),
                     native::crc32(card.flash)}) {}

void SessionRecorder::save(const VmuDevice& card) {
    const uint32_t crc = native::crc32(card.flash);
    if (anySave_ && crc == saved_) return; // a file that could not be written is tried again each field
    anySave_ = true;
    writer_.save(saved_ = crc);
}

void SessionRecorder::end(port::SessionEnd reason, const VmuDevice& card, const HybridMachine& m, const std::string& text) {
    writer_.end(reason, native::crc32(card.flash), native::crc32(m.firmware.flash()), text);
}

ReplayResult replaySession(HybridMachine::Inputs in, const port::Session& session, const std::vector<uint8_t>& flash,
                           const std::vector<uint8_t>& cardImage, const ReplayOptions& options) {
    const auto& h = session.header;
    if (cardImage.size() != VmuDevice::kSize) throw std::runtime_error("the starting card is missing");
    if (native::crc32(flash) != h.flash || native::crc32(cardImage) != h.card)
        throw std::runtime_error("the starting saves are not the ones of this recording");
    if (discIdentity(*in.disc) != h.disc) throw std::runtime_error("the recording was made with another disc");
    if (in.blockCycles != h.blockCycles || in.idleCycles != h.idleCycles)
        throw std::runtime_error("this version runs the game at another pace than the one that recorded");
    const port::FixedClock clock(h.clock);
    in.clock = &clock;
    in.flash.clear();
    in.flashImage = flash;
    NoPicture nothing;
    VmuDevice card;
    card.flash = cardImage;
    HybridMachine m(in);
    m.bus.vmu = &card;
    m.bus.renderBackend = options.backend ? options.backend : &nothing;
    FieldDigest digest;
    uint64_t polls = 0;
    size_t next = 0;
    port::PadState state;
    port::FunctionPad pad([&] {
        for (++polls; next < session.inputs.size() && session.inputs[next].poll <= polls; ++next) state = session.inputs[next].state;
        digest.poll(state);
        return state;
    });
    m.bus.pad = &pad;

    ReplayResult r;
    auto differs = [&](std::string what) {
        r.field = r.fields + 1;
        r.pollAt = polls;
        r.what = std::move(what);
        return r;
    };
    CardSaver saver;
    size_t saves = 0;
    std::optional<uint32_t> saved;
    for (const uint32_t expected : session.digests) {
        if (options.beforeField) options.beforeField(r.fields + 1, card);
        try { runField(m); }
        catch (const legacy::ReturnToConsole&) { return differs("the game asked to leave"); }
        catch (const std::exception& error) { return differs("the game stopped: " + m.describe(error)); }
        if (digest.field(m) != expected) return differs("the state of the game is not the recorded one");
        const bool recorded = saves < session.saves.size() && session.saves[saves].field == r.fields + 1;
        bool written = false;
        if (saver.field(card)) {
            card.dirty = false;
            const uint32_t crc = native::crc32(card.flash);
            if (!saved || crc != *saved) {
                saved = crc;
                written = true;
                if (recorded && session.saves[saves].card != crc) return differs("the memory card is not the recorded one");
            }
        }
        // The last field of an interrupted session may have ended before its save was noted.
        if (written != recorded && (session.end || r.fields + 1 < session.digests.size()))
            return differs(written ? "the card was saved here, and not in the recording" : "the recording saved the card here");
        saves += recorded;
        ++r.fields;
        r.polls = polls;
        if (options.progress && r.fields % 3600 == 0) options.progress(r.fields, session.digests.size());
    }
    if (session.end) {
        const auto& end = *session.end;
        if (end.reason != port::SessionEnd::Closed) { // it ended inside the next field
            std::string how;
            try { runField(m); }
            catch (const legacy::ReturnToConsole&) { how = "jogo"; }
            catch (const std::exception& error) { how = "erro"; r.error = m.describe(error); }
            if (how != (end.reason == port::SessionEnd::GameExit ? "jogo" : "erro")) return differs("the recorded end did not happen: " + end.text);
        }
        if (polls != end.polls) return differs("the number of controller reads is not the recorded one");
        if (native::crc32(card.flash) != end.card) return differs("the final memory card is not the recorded one");
        if (native::crc32(m.firmware.flash()) != end.flash) return differs("the final flash is not the recorded one");
        r.polls = polls;
    }
    r.same = true;
    return r;
}

} // namespace ib::boot
