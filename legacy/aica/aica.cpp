// SPDX-License-Identifier: MIT
#include "aica.hpp"

#include <algorithm>
#include <cmath>

namespace ib::aica {
namespace {
constexpr uint32_t kSh4CyclesPerSample = 4535; // 200 MHz / 44.1 kHz
constexpr int kArmCyclesPerSample = 512;       // 22.5792 MHz / 44.1 kHz
constexpr uint32_t SCIEB = 0x289c, SCIPD = 0x28a0, SCIRE = 0x28a4, SCILV0 = 0x28a8;
constexpr uint32_t MCIEB = 0x28b4, MCIPD = 0x28b8, MCIRE = 0x28bc;
constexpr uint32_t TIMER_A = 0x2890, ARMRST = 0x2c00, REG_L = 0x2d00, REG_M = 0x2d04;
constexpr uint32_t kRamMask = (2u << 20) - 1;
}

Aica::Aica(std::vector<uint8_t>& soundRam) : ram_(soundRam), arm_(*this, soundRam.data(), kRamMask + 1) {
    setReg16(ARMRST, 0x0300);
}

void Aica::reset() {
    arm_.reset();
    running_ = true;
    armBudget_ = 0;
    latched_ = false;
}

bool Aica::mainInterrupt() const { return reg16(MCIEB) & reg16(MCIPD); }

void Aica::run(uint64_t sh4Cycles) {
    sh4Remainder_ += sh4Cycles;
    while (sh4Remainder_ >= kSh4CyclesPerSample) {
        sh4Remainder_ -= kSh4CyclesPerSample;
        if (running_) {
            armBudget_ += kArmCyclesPerSample;
            while (armBudget_ > 0) armBudget_ -= int(arm_.step());
        }
        sample();
    }
}

void Aica::report(unsigned channel, Voice::Event kind) {
    switch (kind) {
    case Voice::Event::KeyOn: ++output.keyOns; break;
    case Voice::Event::KeyOff: ++output.keyOffs; break;
    case Voice::Event::Looped: ++output.loops; break;
    case Voice::Event::Ended: ++output.ends; break;
    default: return;
    }
    if (onVoice) onVoice({samples, uint8_t(channel), kind});
}

void Aica::keyChannels() {
    for (unsigned ch = 0; ch < 64; ++ch) {
        Voice& v = voices_[ch];
        const bool on = reg16(ch * 0x80) & 0x4000;
        if (on && v.releasing()) {
            v.keyOn(VoiceRegs::decode(&regs_[ch * 0x80]), ram_);
            report(ch, Voice::Event::KeyOn);
        } else if (!on && !v.releasing()) {
            v.keyOff();
            report(ch, Voice::Event::KeyOff);
        }
    }
}

void Aica::mix() {
    int64_t left = 0, right = 0;
    unsigned playing = 0;
    for (unsigned ch = 0; ch < 64; ++ch) {
        Voice& v = voices_[ch];
        if (!v.active()) continue;
        ++playing;
        int32_t l, r;
        const Voice::Event e = v.step(VoiceRegs::decode(&regs_[ch * 0x80]), ram_, l, r);
        left += l;
        right += r;
        if (e != Voice::Event::None) report(ch, e);
    }
    const uint16_t common = reg16(0x2800);
    if (common & 0x8000) left = right = (left + right) / 2; // MN: mono
    const int64_t master = masterGainQ15(common & 15);
    left = (left * master) >> 15;
    right = (right * master) >> 15;
    if (common & 0x100) { left >>= 2; right >>= 2; } // DAC18B
    const int16_t outL = int16_t(std::clamp<int64_t>(left, -32768, 32767));
    const int16_t outR = int16_t(std::clamp<int64_t>(right, -32768, 32767));
    output.clipped += (outL != left) + (outR != right);
    ++output.frames;
    output.maxVoices = std::max(output.maxVoices, playing);
    if (outL || outR) ++output.audibleFrames;
    output.peak = std::max({output.peak, std::abs(int32_t(outL)), std::abs(int32_t(outR))});
    output.sumSquares += double(outL) * outL + double(outR) * outR;
    if (!audio) return;
    if (pending_.empty()) pendingFirst_ = samples;
    pending_.push_back(outL);
    pending_.push_back(outR);
    if (pending_.size() >= kBlockFrames * 2) flushAudio();
}

void Aica::flushAudio() {
    if (!audio || pending_.empty()) return;
    audio->play({pendingFirst_, pending_});
    pending_.clear();
}

void Aica::sample() {
    mix();
    ++samples;
    uint16_t sci = reg16(SCIPD), mci = reg16(MCIPD);
    for (unsigned i = 0; i < 3; ++i) {
        if (--timerStep_[i] != 0) continue;
        const uint16_t t = reg16(TIMER_A + 4 * i);
        timerStep_[i] = 1u << ((t >> 8) & 7);
        const uint16_t count = uint16_t((t + 1) & 0xff);
        setReg16(TIMER_A + 4 * i, uint16_t((t & 0xff00) | count));
        if (count == 0) { sci |= uint16_t(0x40 << i); mci |= uint16_t(0x40 << i); }
    }
    sci |= 0x400;
    mci |= 0x400;
    setReg16(SCIPD, sci);
    setReg16(MCIPD, mci);
    updateArm();
}

void Aica::updateArm() {
    const uint32_t pending = reg16(SCIEB) & reg16(SCIPD);
    if (!latched_ && pending) {
        unsigned bit = 0;
        while (!(pending & (1u << bit))) ++bit;
        const uint32_t mask = 1u << (bit > 7 ? 7 : bit);
        latchedLevel_ = (reg16(SCILV0) & mask ? 1 : 0) | (reg16(SCILV0 + 4) & mask ? 2 : 0) |
                        (reg16(SCILV0 + 8) & mask ? 4 : 0);
        latched_ = true;
    }
    arm_.setFiq(latched_);
}

uint32_t Aica::readRegister(uint32_t offset, unsigned width) { return readReg(offset, width, false); }
void Aica::writeRegister(uint32_t offset, unsigned width, uint32_t value) { writeReg(offset, width, value, false); }

uint32_t Aica::readReg(uint32_t o, unsigned width, bool arm) {
    o &= 0x7fff;
    if (arm && (o & ~1u) == REG_L) return latchedLevel_;
    if (arm && (o & ~1u) == REG_M) return 0;
    const uint32_t w = o & ~1u;
    if (w == 0x2808) setReg16(0x2808, uint16_t((reg16(0x2808) & 0xff) | 0x0900)); // MIDI FIFOs empty
    if (w == 0x2810) {
        // Channel monitor: loop flag, envelope phase and level of MSLC.
        Voice& v = voices_[(reg16(0x280c) >> 8) & 63];
        // Level of a playing voice (10-bit attenuation); a stopped voice reads all ones.
        const uint32_t eg = v.active() ? v.envelope() : 0x1fff;
        setReg16(0x2810, uint16_t((v.looped ? 0x8000 : 0) | unsigned(v.phase()) << 13 | eg));
        if (width != 1 || (o & 1)) v.looped = false;
    }
    if (w == 0x2814) setReg16(0x2814, uint16_t(voices_[(reg16(0x280c) >> 8) & 63].position()));
    if (width == 1) return regs_[o];
    return reg16(o);
}

void Aica::writeReg(uint32_t o, unsigned width, uint32_t v, bool arm) {
    o &= 0x7fff;
    if (width == 1) {
        const uint16_t old = reg16(o);
        const uint16_t merged = o & 1 ? uint16_t((old & 0x00ff) | (v & 0xff) << 8) : uint16_t((old & 0xff00) | (v & 0xff));
        // Byte writes to the interrupt registers only carry the written byte's bits.
        const uint16_t only = o & 1 ? uint16_t((v & 0xff) << 8) : uint16_t(v & 0xff);
        const uint32_t w = o & ~1u;
        if (w == SCIPD || w == SCIRE || w == MCIPD || w == MCIRE || w == REG_M) write16(w, only, arm);
        else write16(w, merged, arm);
        return;
    }
    write16(o & ~1u, uint16_t(v), arm);
}

void Aica::write16(uint32_t o, uint16_t v, bool arm) {
    if (o < 0x2000) {
        setReg16(o, (o & 0x7f) == 0 ? uint16_t(v & 0x7fff) : v); // KYONEX is not stored
        if ((o & 0x7f) == 0 && (v & 0x8000)) keyChannels(); // KYONEX
        return;
    }
    switch (o) {
    case SCIEB: setReg16(o, v & 0x7ff); updateArm(); return;
    case SCIPD: if (v & 0x20) setReg16(SCIPD, reg16(SCIPD) | 0x20); updateArm(); return;
    case SCIRE: setReg16(SCIPD, reg16(SCIPD) & ~v); updateArm(); return;
    case MCIEB: setReg16(o, v & 0x7ff); return;
    case MCIPD: if (v & 0x20) setReg16(MCIPD, reg16(MCIPD) | 0x20); return;
    case MCIRE: setReg16(MCIPD, reg16(MCIPD) & ~v); return;
    case TIMER_A: case TIMER_A + 4: case TIMER_A + 8: {
        const unsigned i = (o - TIMER_A) / 4;
        const unsigned step = 1u << ((v >> 8) & 7);
        if (step != (1u << ((reg16(o) >> 8) & 7))) timerStep_[i] = step;
        setReg16(o, v);
        return;
    }
    case REG_L: return;
    case REG_M:
        if (arm && (v & 1)) { latched_ = false; updateArm(); }
        return;
    case ARMRST: {
        const bool held = reg16(ARMRST) & 1;
        setReg16(o, v);
        if (held && !(v & 1)) reset();
        if (v & 1) running_ = false;
        return;
    }
    case 0x288c:
        setReg16(o, v);
        if (v & 1) { // internal DMA: not modelled, completes immediately
            setReg16(o, uint16_t(v & ~1u));
            setReg16(SCIPD, reg16(SCIPD) | 0x10);
            setReg16(MCIPD, reg16(MCIPD) | 0x10);
            updateArm();
        }
        return;
    default:
        setReg16(o, v);
        return;
    }
}

// ARM view: sound RAM below 0x00800000, registers at 0x00800000.
uint32_t Aica::read32(uint32_t a) {
    if (a < 0x00800000) {
        const uint32_t o = a & kRamMask & ~3u;
        return ram_[o] | ram_[o+1] << 8 | ram_[o+2] << 16 | uint32_t(ram_[o+3]) << 24;
    }
    if ((a & 0xff8000) == 0x800000) return readReg(a, 4, true);
    return 0;
}
uint16_t Aica::read16(uint32_t a) {
    if (a < 0x00800000) { const uint32_t o = a & kRamMask & ~1u; return uint16_t(ram_[o] | ram_[o+1] << 8); }
    if ((a & 0xff8000) == 0x800000) return uint16_t(readReg(a, 2, true));
    return 0;
}
uint8_t Aica::read8(uint32_t a) {
    if (a < 0x00800000) return ram_[a & kRamMask];
    if ((a & 0xff8000) == 0x800000) return uint8_t(readReg(a, 1, true));
    return 0;
}
void Aica::write32(uint32_t a, uint32_t v) {
    if (a < 0x00800000) {
        const uint32_t o = a & kRamMask & ~3u;
        for (int i = 0; i < 4; ++i) ram_[o+i] = uint8_t(v >> (8*i));
    } else if ((a & 0xff8000) == 0x800000) writeReg(a, 4, v, true);
}
void Aica::write16(uint32_t a, uint16_t v) {
    if (a < 0x00800000) { const uint32_t o = a & kRamMask & ~1u; ram_[o] = uint8_t(v); ram_[o+1] = uint8_t(v >> 8); }
    else if ((a & 0xff8000) == 0x800000) writeReg(a, 2, v, true);
}
void Aica::write8(uint32_t a, uint8_t v) {
    if (a < 0x00800000) ram_[a & kRamMask] = v;
    else if ((a & 0xff8000) == 0x800000) writeReg(a, 1, v, true);
}

} // namespace ib::aica
