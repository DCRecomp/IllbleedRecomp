// SPDX-License-Identifier: MIT
#include "aica_voice.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace ib::aica {
namespace {

constexpr uint32_t kRamMask = (2u << 20) - 1;
constexpr uint32_t kEnvMax = 0x3ffu << Voice::kEnvFraction;
constexpr uint32_t kEnvKeyOn = 0x3ffu << Voice::kEnvFraction; // key-on starts from silence

// Envelope times of the AICA rate indices, in milliseconds (hardware
// specification). Negative: the envelope does not move; zero: immediate.
constexpr std::array<double, 64> kAttackMs = {
    -1, -1, 8100, 6900, 6000, 4800, 4000, 3400, 3000, 2400, 2000, 1700, 1500, 1200, 1000, 860,
    760, 600, 500, 430, 380, 300, 250, 220, 190, 150, 130, 110, 95, 76, 63, 55,
    47, 38, 31, 27, 24, 19, 15, 13, 12, 9.4, 7.9, 6.8, 6.0, 4.7, 3.8, 3.4,
    3.0, 2.4, 2.0, 1.8, 1.6, 1.3, 1.1, 0.93, 0.85, 0.65, 0.53, 0.44, 0.40, 0.35, 0, 0};
constexpr std::array<double, 64> kDecayMs = {
    -1, -1, 118200, 101300, 88600, 70900, 59100, 50700, 44300, 35500, 29600, 25300, 22200, 17700, 14800, 12700,
    11100, 8900, 7400, 6300, 5500, 4400, 3700, 3200, 2800, 2200, 1800, 1600, 1400, 1100, 920, 790,
    690, 550, 460, 390, 340, 270, 230, 200, 170, 140, 110, 98, 85, 68, 57, 49,
    43, 34, 28, 25, 22, 18, 14, 12, 11, 8.5, 7.1, 6.1, 5.4, 4.3, 3.6, 3.1};

struct EnvelopeTables {
    // Attack: attenuation shrinks by env * attack[i] / 2^32 + 1 per sample,
    // going from silence (0x3ff) to full level in the listed time.
    std::array<uint64_t, 64> attack{};
    std::array<bool, 64> attackHold{}, attackInstant{};
    // Decay and release: linear increase per sample over the full range.
    std::array<uint32_t, 64> linear{};
    std::array<int32_t, 256> gain{};
    std::array<int32_t, 16> master{};
    EnvelopeTables() {
        for (unsigned i = 0; i < 64; ++i) {
            const double na = 44.1 * kAttackMs[i];
            attackHold[i] = kAttackMs[i] < 0;
            attackInstant[i] = kAttackMs[i] == 0;
            if (na > 0) attack[i] = uint64_t(std::llround((1.0 - std::pow(1023.0, -1.0 / na)) * 4294967296.0));
            const double nd = 44.1 * kDecayMs[i];
            if (kDecayMs[i] == 0) linear[i] = kEnvMax;
            else if (nd > 0) linear[i] = uint32_t(std::lround(double(kEnvMax | 0xffffu) / nd));
        }
        for (unsigned i = 0; i < 255; ++i) gain[i] = int32_t(std::lround(32768.0 * std::pow(2.0, -double(i) / 16.0)));
        gain[255] = 0;
        for (unsigned i = 1; i < 16; ++i) master[i] = int32_t(std::lround(32768.0 * std::pow(2.0, -double(15 - i) / 2.0)));
    }
};
const EnvelopeTables& tables() {
    static const EnvelopeTables t;
    return t;
}

uint16_t field(const uint8_t* block, unsigned index) {
    return uint16_t(block[index * 4] | block[index * 4 + 1] << 8);
}

// Yamaha 4-bit ADPCM step multipliers (x/256) by code magnitude.
constexpr std::array<int32_t, 8> kAdpcmStep = {230, 230, 230, 230, 307, 409, 512, 614};

} // namespace

VoiceRegs VoiceRegs::decode(const uint8_t* b) {
    VoiceRegs r;
    const uint16_t w0 = field(b, 0);
    r.start = (uint32_t(w0 & 0x7f) << 16 | field(b, 1)) & kRamMask;
    r.format = (w0 >> 7) & 3;
    r.loop = w0 & 0x200;
    r.noise = w0 & 0x400;
    r.loopStart = field(b, 2);
    r.loopEnd = field(b, 3);
    const uint16_t eg1 = field(b, 4), eg2 = field(b, 5);
    r.ar = eg1 & 31;
    r.d1r = (eg1 >> 6) & 31;
    r.d2r = (eg1 >> 11) & 31;
    r.rr = eg2 & 31;
    r.dl = (eg2 >> 5) & 31;
    r.krs = (eg2 >> 10) & 15;
    r.linkLoop = eg2 & 0x4000;
    const uint16_t pitch = field(b, 6);
    r.fns = pitch & 0x3ff;
    r.oct = int((pitch >> 11) & 15);
    if (r.oct >= 8) r.oct -= 16;
    r.imxl = (field(b, 8) >> 4) & 15;
    const uint16_t pan = field(b, 9);
    r.dipan = pan & 31;
    r.disdl = (pan >> 8) & 15;
    const uint16_t level = field(b, 10);
    r.voff = level & 0x40;
    r.filter = !(level & 0x20);
    r.q = level & 31;
    for (unsigned i = 0; i < 5; ++i) r.flv[i] = uint16_t(field(b, 11 + i) & 0x1fff);
    const uint16_t fr1 = field(b, 16), fr2 = field(b, 17);
    r.fDecay1 = fr1 & 31;
    r.fAttack = (fr1 >> 8) & 31;
    r.fRelease = fr2 & 31;
    r.fDecay2 = (fr2 >> 8) & 31;
    r.tl = level >> 8;
    if (r.format == 0) r.start &= ~1u;
    return r;
}

uint32_t VoiceRegs::pitchStep() const {
    const uint32_t base = 1024u | fns;
    return oct >= 0 ? base << oct : base >> -oct;
}

unsigned VoiceRegs::effectiveRate(unsigned rate) const {
    if (rate == 0) return 0; // a zero rate holds the envelope
    int scaled = int(rate) * 2;
    if (krs != 15) {
        // Higher notes decay faster: two rate steps per octave above KRS's base, plus the
        // upper half of the octave (FNS bit 9).
        const int note = 2 * (oct + int(krs)) + int((fns >> 9) & 1);
        scaled += std::max(0, note);
    }
    return unsigned(std::min(scaled, 63));
}

int32_t gainQ15(unsigned attenuation) { return tables().gain[std::min(attenuation, 255u)]; }
unsigned sendAttenuation(unsigned level) { return level == 0 ? 255u : (15u - (level & 15)) * 8u; }
int32_t masterGainQ15(unsigned mvol) { return tables().master[mvol & 15]; }

int32_t Voice::fetch(const VoiceRegs& r, const std::vector<uint8_t>& ram, uint32_t index) {
    if (r.noise) {
        noise_ = noise_ * 1103515245u + 12345u;
        return int16_t(noise_ >> 16);
    }
    switch (r.format) {
    case 0: {
        const uint32_t a = (r.start + index * 2) & kRamMask;
        return int16_t(ram[a] | ram[(a + 1) & kRamMask] << 8);
    }
    case 1: return int32_t(int8_t(ram[(r.start + index) & kRamMask])) * 256;
    default: {
        const uint8_t byte = ram[(r.start + index / 2) & kRamMask];
        const unsigned code = index & 1 ? byte >> 4 : byte & 15;
        const unsigned magnitude = code & 7;
        const int32_t delta = std::min((quant_ * int32_t(2 * magnitude + 1)) >> 3, 0x7fff);
        predicted_ = std::clamp(code & 8 ? predicted_ - delta : predicted_ + delta, -32768, 32767);
        quant_ = std::clamp((quant_ * kAdpcmStep[magnitude]) >> 8, 127, 24576);
        decoded_ = index + 1;
        if (r.format == 2 && index == r.loopStart && !haveLoopState_) {
            haveLoopState_ = true;
            loopValue_ = predicted_;
            loopQuant_ = quant_;
        }
        return predicted_;
    }
    }
}

void Voice::keyOn(const VoiceRegs& r, const std::vector<uint8_t>& ram) {
    active_ = true;
    phase_ = EgPhase::Attack;
    env_ = kEnvKeyOn;
    ca_ = frac_ = 0;
    looped = false;
    predicted_ = 0;
    quant_ = 127;
    decoded_ = 0;
    haveLoopState_ = false;
    current_ = fetch(r, ram, 0);
    next_ = fetch(r, ram, 1);
    filterPhase_ = EgPhase::Attack;
    cutoff_ = uint32_t(r.flv[0]) << kEnvFraction;
    x1_ = x2_ = y1_ = y2_ = 0;
    filterValue_ = 0xffffffffu; // coefficients computed on the first sample
}

void Voice::keyOff() {
    if (phase_ != EgPhase::Release) phase_ = EgPhase::Release;
    filterPhase_ = EgPhase::Release;
}

// The cutoff moves linearly toward the target of each phase (FLV1 attack,
// FLV2 decay 1, FLV3 decay 2, FLV4 release) at the envelope rates; attack and
// decay 1 advance when they reach their target, decay 2 holds.
void Voice::stepFilterEnvelope(const VoiceRegs& r) {
    static constexpr unsigned kTarget[4] = {1, 2, 3, 4};
    const unsigned rates[4] = {r.fAttack, r.fDecay1, r.fDecay2, r.fRelease};
    const unsigned phase = unsigned(filterPhase_);
    const uint32_t target = uint32_t(r.flv[kTarget[phase]]) << kEnvFraction;
    const uint32_t step = tables().linear[r.effectiveRate(rates[phase])];
    if (cutoff_ < target) cutoff_ += std::min(step, target - cutoff_);
    else if (cutoff_ > target) cutoff_ -= std::min(step, cutoff_ - target);
    else if (filterPhase_ == EgPhase::Attack || filterPhase_ == EgPhase::Decay1)
        filterPhase_ = EgPhase(phase + 1);
}

// Resonant low-pass: a second-order (biquad) low-pass from the standard
// analog-prototype design, unity gain at DC. Own register model:
//   cutoff  fc = 22050 Hz * 2^((FLV - 0x1fff) / 512): 512 steps per octave,
//           0x1fff open (limited to 0.45 of the sample rate);
//   Q       resonance 0.7071 * 2^((Q - 4) / 6): Q 4 is flat, lower values
//           damp, higher values ring (limited to 0.5..12).
int32_t Voice::lowPass(const VoiceRegs& r, int32_t sample) {
    const uint32_t value = cutoff();
    if (value != filterValue_ || r.q != filterQ_) {
        filterValue_ = value;
        filterQ_ = r.q;
        constexpr double kRate = 44100.0, kPi = 3.14159265358979323846;
        const double fc = std::min(22050.0 * std::exp2((double(value) - 8191.0) / 512.0), 0.45 * kRate);
        const double q = std::clamp(0.70710678 * std::exp2((double(r.q) - 4.0) / 6.0), 0.5, 12.0);
        const double w = 2.0 * kPi * std::max(fc, 10.0) / kRate;
        const double alpha = std::sin(w) / (2.0 * q), cw = std::cos(w);
        const double a0 = 1.0 + alpha;
        b0_ = (1.0 - cw) / 2.0 / a0;
        b1_ = (1.0 - cw) / a0;
        a1_ = -2.0 * cw / a0;
        a2_ = (1.0 - alpha) / a0;
    }
    double y = b0_ * (sample + x2_) + b1_ * x1_ - a1_ * y1_ - a2_ * y2_;
    y = std::clamp(y, -32768.0, 32767.0);
    x2_ = x1_;
    x1_ = sample;
    y2_ = y1_;
    y1_ = y;
    return int32_t(std::lround(y));
}

void Voice::stepEnvelope(const VoiceRegs& r) {
    const auto& t = tables();
    switch (phase_) {
    case EgPhase::Attack: {
        const unsigned i = r.effectiveRate(r.ar);
        if (t.attackHold[i]) break;
        const uint64_t drop = t.attackInstant[i] ? env_ : ((uint64_t(env_) * t.attack[i]) >> 32) + 1;
        if (drop >= env_) {
            env_ = 0;
            if (!r.linkLoop) phase_ = EgPhase::Decay1;
        } else {
            env_ -= uint32_t(drop);
        }
        break;
    }
    case EgPhase::Decay1:
        env_ = std::min(env_ + t.linear[r.effectiveRate(r.d1r)], kEnvMax);
        if (envelope() >= (r.dl << 5)) phase_ = EgPhase::Decay2;
        break;
    case EgPhase::Decay2:
        env_ = std::min(env_ + t.linear[r.effectiveRate(r.d2r)], kEnvMax);
        if (env_ >= kEnvMax) phase_ = EgPhase::Release;
        break;
    case EgPhase::Release:
        env_ = std::min(env_ + t.linear[r.effectiveRate(r.rr)], kEnvMax);
        break;
    }
}

Voice::Event Voice::advance(const VoiceRegs& r, const std::vector<uint8_t>& ram) {
    const uint32_t index = ca_ + 1;
    if (r.linkLoop && phase_ == EgPhase::Attack && index >= r.loopStart) phase_ = EgPhase::Decay1;
    // The long-stream ADPCM format compares in 4-sample units.
    const uint32_t compared = r.format == 3 ? index & ~3u : index;
    if (compared < r.loopEnd) {
        ca_ = index;
        current_ = next_;
        next_ = fetch(r, ram, ca_ + 1);
        return Event::None;
    }
    looped = true;
    if (!r.loop) {
        active_ = false;
        phase_ = EgPhase::Release;
        env_ = kEnvMax;
        ca_ = 0;
        current_ = next_ = 0;
        return Event::Ended;
    }
    ca_ = r.loopStart;
    if (r.format == 2 && haveLoopState_) {
        // ADPCM loops restart the predictor from its state at the loop start.
        predicted_ = loopValue_;
        quant_ = loopQuant_;
        decoded_ = r.loopStart + 1;
        current_ = loopValue_;
    } else {
        current_ = fetch(r, ram, ca_);
    }
    next_ = fetch(r, ram, ca_ + 1);
    return Event::Looped;
}

Voice::Event Voice::step(const VoiceRegs& r, const std::vector<uint8_t>& ram, int32_t& left, int32_t& right) {
    left = right = 0;
    if (!active_) return Event::None;
    int32_t sample = current_ + (((next_ - current_) * int32_t(frac_)) >> 10);
    if (r.filter) sample = lowPass(r, sample);
    const unsigned base = r.voff ? 0u : r.tl + (envelope() >> 2);
    // The effect DSP is not modelled: a channel heard only through the effect
    // send plays dry, 24 dB below the send level.
    unsigned direct = sendAttenuation(r.disdl);
    if (r.disdl == 0 && r.imxl != 0) direct = sendAttenuation(r.imxl) + 64;
    const unsigned pan = sendAttenuation(15 - (r.dipan & 15));
    const unsigned attLeft = base + direct + (r.dipan & 0x10 ? 0u : pan);
    const unsigned attRight = base + direct + (r.dipan & 0x10 ? pan : 0u);
    left = int32_t((int64_t(sample) * gainQ15(attLeft)) >> 15);
    right = int32_t((int64_t(sample) * gainQ15(attRight)) >> 15);

    stepEnvelope(r);
    if (r.filter) stepFilterEnvelope(r);
    if (phase_ == EgPhase::Release && env_ >= kEnvMax) {
        active_ = false;
        ca_ = 0;
        return Event::Ended;
    }
    Event event = Event::None;
    frac_ += r.pitchStep();
    while (frac_ >= 1024 && active_) {
        frac_ -= 1024;
        const Event e = advance(r, ram);
        if (e != Event::None) event = e;
    }
    return event;
}

} // namespace ib::aica
