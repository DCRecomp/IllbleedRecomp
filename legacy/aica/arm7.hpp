// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <bit>
#include <cstdint>
#include <cstring>

namespace ib::aica {

class ArmBus {
public:
    virtual ~ArmBus() = default;
    virtual uint32_t read32(uint32_t a) = 0;
    virtual uint8_t read8(uint32_t a) = 0;
    virtual uint16_t read16(uint32_t a) = 0;
    virtual void write32(uint32_t a, uint32_t v) = 0;
    virtual void write16(uint32_t a, uint16_t v) = 0;
    virtual void write8(uint32_t a, uint8_t v) = 0;
};

// ARM7DI interpreter for the AICA sound CPU: ARM state, ARMv4 data
// processing, multiply, single, halfword and block transfers, swap,
// status-register moves, software interrupt and FIQ.
class Arm7 {
public:
    // `ram` (optional): sound RAM of `ramSize` bytes, a power of two, seen below
    // 0x00800000; the CPU then reads and writes it without the bus.
    explicit Arm7(ArmBus& bus, uint8_t* ram = nullptr, uint32_t ramSize = 0)
        : bus_(bus), ram_(std::endian::native == std::endian::little ? ram : nullptr),
          ramMask_(ramSize - 1), ramEnd_(ram_ ? 0x00800000u : 0u) {}
    void reset();
    // Executes one instruction (or takes a pending FIQ); returns cycles.
    unsigned step();
    void setFiq(bool line) { fiq_ = line; }
    uint32_t pc() const { return r_[15]; }
    uint32_t r(unsigned n) const { return r_[n & 15]; }
    uint32_t cpsr() const { return cpsr_; }
    uint64_t instructions = 0, undefined = 0;

private:
    enum : uint32_t { USR = 0x10, FIQ = 0x11, IRQ = 0x12, SVC = 0x13, ABT = 0x17, UND = 0x1b, SYS = 0x1f };
    enum : uint32_t { N = 1u << 31, Z = 1u << 30, C = 1u << 29, V = 1u << 28, I = 1u << 7, F = 1u << 6 };
    ArmBus& bus_;
    uint8_t* ram_;
    uint32_t ramMask_, ramEnd_;
    // Word and halfword addresses are aligned down, as on the bus.
    uint32_t read32(uint32_t a) {
        if (a >= ramEnd_) return bus_.read32(a);
        uint32_t v;
        std::memcpy(&v, ram_ + (a & ramMask_ & ~3u), 4);
        return v;
    }
    uint8_t read8(uint32_t a) {
        if (a < ramEnd_) return ram_[a & ramMask_];
        return bus_.read8(a);
    }
    void write32(uint32_t a, uint32_t v) {
        if (a < ramEnd_) std::memcpy(ram_ + (a & ramMask_ & ~3u), &v, 4);
        else bus_.write32(a, v);
    }
    void write8(uint32_t a, uint8_t v) {
        if (a < ramEnd_) ram_[a & ramMask_] = v;
        else bus_.write8(a, v);
    }
    std::array<uint32_t, 16> r_{}; // r_[15] = address of the next instruction
    uint32_t cpsr_ = SVC | I | F, spsr_ = 0;
    // Banked storage: [0] usr/sys, [1] fiq, [2] irq, [3] svc, [4] abt, [5] und
    std::array<std::array<uint32_t, 2>, 6> bank13_{};
    std::array<uint32_t, 5> usr8_{}, fiq8_{};
    std::array<uint32_t, 6> spsrBank_{};
    bool fiq_ = false;

    static unsigned bankOf(uint32_t mode);
    void setMode(uint32_t mode);
    void setCpsr(uint32_t value);
    bool condition(uint32_t cond) const;
    uint32_t reg(unsigned n, uint32_t pcOffset = 8) const { return n == 15 ? r_[15] - 4 + pcOffset : r_[n]; }
    void exception(uint32_t mode, uint32_t vector, uint32_t returnAddress, bool disableFiq);
    uint32_t shifter(uint32_t instr, bool& carry, unsigned& cycles);
    unsigned transfer(uint32_t instr, uint32_t addr);
    unsigned dataProcessing(uint32_t instr);
    unsigned singleTransfer(uint32_t instr);
    unsigned halfwordTransfer(uint32_t instr);
    unsigned blockTransfer(uint32_t instr);
    unsigned multiply(uint32_t instr);
    unsigned multiplyLong(uint32_t instr);
    uint32_t load32(uint32_t a);
};

} // namespace ib::aica
