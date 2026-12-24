// SPDX-License-Identifier: MIT
#pragma once
// AICA channel synthesis (IB14): one of the 64 sample voices. A voice reads
// 16-bit PCM, 8-bit PCM or 4-bit Yamaha ADPCM from sound RAM, steps through
// it at the pitch set by OCT/FNS with linear interpolation, loops between
// LSA and LEA, shapes the level with the amplitude envelope (attack, two
// decays, release), filters it with the two-pole low-pass and its own
// envelope, and pans the result to the two direct outputs.
// Not modelled: the effect DSP and the LFOs.
#include <array>
#include <cstdint>
#include <vector>

namespace ib::aica {

enum class EgPhase : uint8_t { Attack = 0, Decay1 = 1, Decay2 = 2, Release = 3 };

// The channel registers that drive synthesis, decoded from the 0x80-byte block.
struct VoiceRegs {
    uint32_t start = 0;      // SA, byte address in sound RAM
    unsigned format = 0;     // PCMS: 0 PCM16, 1 PCM8, 2 ADPCM, 3 ADPCM stream
    bool loop = false;       // LPCTL
    bool noise = false;      // SSCTL
    uint32_t loopStart = 0, loopEnd = 0; // LSA, LEA in samples
    unsigned ar = 0, d1r = 0, d2r = 0, rr = 0, dl = 0, krs = 0;
    bool linkLoop = false;   // LPSLNK: attack ends when the loop start is reached
    unsigned fns = 0;
    int oct = 0;             // signed octave, -8..7
    unsigned disdl = 0, dipan = 0, tl = 0, imxl = 0;
    bool voff = false;       // envelope and TL bypassed
    bool filter = false;     // low-pass on (LPOFF clear)
    unsigned q = 0;          // filter resonance
    std::array<uint16_t, 5> flv{}; // filter cutoff targets FLV0..FLV4 (13 bits)
    unsigned fAttack = 0, fDecay1 = 0, fDecay2 = 0, fRelease = 0; // FAR, FD1R, FD2R, FRR

    static VoiceRegs decode(const uint8_t* block);
    // Phase step per output sample in 1/1024 sample units.
    uint32_t pitchStep() const;
    // Envelope rate index 0..63 after key-rate scaling.
    unsigned effectiveRate(unsigned rate) const;
};

class Voice {
public:
    enum class Event : uint8_t { None, KeyOn, KeyOff, Looped, Ended };

    void keyOn(const VoiceRegs& r, const std::vector<uint8_t>& ram);
    void keyOff();
    // Produces one output sample on the two direct outputs (16-bit scale,
    // before the master volume) and advances the voice. Returns the event the
    // sample caused (loop or end), if any.
    Event step(const VoiceRegs& r, const std::vector<uint8_t>& ram, int32_t& left, int32_t& right);

    bool active() const { return active_; }
    bool releasing() const { return phase_ == EgPhase::Release; }
    EgPhase phase() const { return phase_; }
    // Envelope attenuation, 0 (full level) .. 0x3ff (silent).
    uint32_t envelope() const { return env_ >> kEnvFraction; }
    uint32_t position() const { return ca_; }
    uint32_t cutoff() const { return cutoff_ >> kEnvFraction; }
    // Loop flag of the channel monitor; cleared by the monitor read.
    bool looped = false;

    static constexpr unsigned kEnvFraction = 16;

private:
    int32_t fetch(const VoiceRegs& r, const std::vector<uint8_t>& ram, uint32_t index);
    void stepEnvelope(const VoiceRegs& r);
    Event advance(const VoiceRegs& r, const std::vector<uint8_t>& ram);

    bool active_ = false;
    EgPhase phase_ = EgPhase::Release;
    uint32_t env_ = 0x3ffu << kEnvFraction;
    uint32_t ca_ = 0, frac_ = 0;
    int32_t current_ = 0, next_ = 0;
    // ADPCM predictor: value and step of the last decoded sample.
    int32_t predicted_ = 0, quant_ = 127;
    uint32_t decoded_ = 0;           // index of the next sample the predictor decodes
    bool haveLoopState_ = false;     // predictor state at the loop start
    int32_t loopValue_ = 0, loopQuant_ = 127;
    uint32_t noise_ = 1;
    // Low-pass filter: cutoff envelope (13.16 fixed point) and two output taps.
    EgPhase filterPhase_ = EgPhase::Release;
    uint32_t cutoff_ = 0;
    double x1_ = 0, x2_ = 0, y1_ = 0, y2_ = 0;
    double b0_ = 1, b1_ = 0, a1_ = 0, a2_ = 0; // biquad, b2 = b0
    uint32_t filterValue_ = 0xffffffffu;
    unsigned filterQ_ = 0;
    void stepFilterEnvelope(const VoiceRegs& r);
    int32_t lowPass(const VoiceRegs& r, int32_t sample);
};

// Attenuation (0.375 dB units, 0..255, 255 = silent) to Q15 gain.
int32_t gainQ15(unsigned attenuation);
// Level send table of DISDL/IMXL/pan (0.375 dB units; index 0 = silent).
unsigned sendAttenuation(unsigned level);
// MVOL 0..15 to Q15 gain (0 = silent, 3 dB per step).
int32_t masterGainQ15(unsigned mvol);

} // namespace ib::aica
