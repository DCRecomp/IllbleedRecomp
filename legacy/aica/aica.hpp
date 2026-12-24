// SPDX-License-Identifier: MIT
#pragma once

#include "aica_voice.hpp"
#include "arm7.hpp"
#include "ib/port/port.hpp"
#include "legacy/boot/boot_bus.hpp"

#include <array>
#include <functional>
#include <vector>

namespace ib::aica {

// AICA model: registers, the three sample timers, the sound-CPU and
// main-CPU interrupt controllers, the ARM7 that runs the game's sound driver
// and (IB14) the 64 sample voices with the master mix. Each 44.1 kHz tick
// produces one stereo frame for the audio sink. The effect DSP is not
// modelled (see aica_voice.hpp).
class Aica final : public boot::SoundCpu, private ArmBus {
public:
    explicit Aica(std::vector<uint8_t>& soundRam);
    void reset() override;
    void run(uint64_t sh4Cycles) override;
    uint32_t readRegister(uint32_t offset, unsigned width) override;
    void writeRegister(uint32_t offset, unsigned width, uint32_t value) override;
    bool mainInterrupt() const override;

    uint64_t samples = 0;
    const Arm7& cpu() const { return arm_; }
    Arm7& cpu() { return arm_; }

    // Audio output (IB14): blocks of kBlockFrames stereo frames; none when unset.
    static constexpr size_t kBlockFrames = 512;
    port::AudioSink* audio = nullptr;
    void flushAudio();
    // Voice events for validation: key-on, key-off, loop and end, by sample.
    struct VoiceEvent {
        uint64_t sample;
        uint8_t channel;
        Voice::Event kind;
    };
    std::function<void(const VoiceEvent&)> onVoice;
    // Output measurement since power-on.
    struct OutputStats {
        uint64_t frames = 0, audibleFrames = 0, clipped = 0, keyOns = 0, keyOffs = 0, loops = 0, ends = 0;
        int32_t peak = 0;
        double sumSquares = 0;
        unsigned maxVoices = 0;
    } output;
    const Voice& voice(unsigned channel) const { return voices_[channel & 63]; }

private:
    std::vector<uint8_t>& ram_;
    std::array<uint8_t, 0x8000> regs_{};
    Arm7 arm_;
    bool running_ = false;
    uint64_t sh4Remainder_ = 0;
    int armBudget_ = 0;
    std::array<unsigned, 3> timerStep_{1, 1, 1};
    std::array<Voice, 64> voices_{};
    std::vector<int16_t> pending_;
    uint64_t pendingFirst_ = 0;
    bool latched_ = false;
    uint32_t latchedLevel_ = 0;

    uint16_t reg16(uint32_t o) const { return uint16_t(regs_[o & 0x7ffe] | regs_[(o & 0x7ffe) + 1] << 8); }
    void setReg16(uint32_t o, uint16_t v) { regs_[o & 0x7ffe] = uint8_t(v); regs_[(o & 0x7ffe) + 1] = uint8_t(v >> 8); }
    uint32_t readReg(uint32_t offset, unsigned width, bool arm);
    void writeReg(uint32_t offset, unsigned width, uint32_t value, bool arm);
    void write16(uint32_t offset, uint16_t value, bool arm);
    void sample();
    void mix();
    void keyChannels();
    void report(unsigned channel, Voice::Event kind);
    void updateArm();

    uint32_t read32(uint32_t a) override;
    uint8_t read8(uint32_t a) override;
    uint16_t read16(uint32_t a) override;
    void write32(uint32_t a, uint32_t v) override;
    void write16(uint32_t a, uint16_t v) override;
    void write8(uint32_t a, uint8_t v) override;
};

} // namespace ib::aica
