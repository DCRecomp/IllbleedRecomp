// SPDX-License-Identifier: MIT
#include "arm7.hpp"

namespace ib::aica {

unsigned Arm7::bankOf(uint32_t mode) {
    switch (mode & 0x1f) {
    case FIQ: return 1;
    case IRQ: return 2;
    case SVC: return 3;
    case ABT: return 4;
    case UND: return 5;
    default: return 0;
    }
}

void Arm7::setMode(uint32_t mode) {
    const uint32_t old = cpsr_ & 0x1f;
    mode &= 0x1f;
    const unsigned ob = bankOf(old), nb = bankOf(mode);
    if (ob != nb) {
        bank13_[ob] = {r_[13], r_[14]};
        r_[13] = bank13_[nb][0];
        r_[14] = bank13_[nb][1];
        spsrBank_[ob] = spsr_;
        spsr_ = spsrBank_[nb];
    }
    const bool wasFiq = old == FIQ, isFiq = mode == FIQ;
    if (wasFiq != isFiq) {
        for (unsigned i = 0; i < 5; ++i) {
            if (wasFiq) { fiq8_[i] = r_[8+i]; r_[8+i] = usr8_[i]; }
            else { usr8_[i] = r_[8+i]; r_[8+i] = fiq8_[i]; }
        }
    }
    cpsr_ = (cpsr_ & ~0x1fu) | mode;
}

void Arm7::setCpsr(uint32_t value) {
    setMode(value & 0x1f);
    cpsr_ = value;
}

void Arm7::reset() {
    r_.fill(0);
    bank13_ = {};
    usr8_ = {};
    fiq8_ = {};
    spsrBank_ = {};
    spsr_ = 0;
    cpsr_ = SVC | I | F;
    r_[15] = 0;
    fiq_ = false;
}

void Arm7::exception(uint32_t mode, uint32_t vector, uint32_t ret, bool disableFiq) {
    const uint32_t saved = cpsr_;
    setMode(mode);
    spsr_ = saved;
    r_[14] = ret;
    cpsr_ |= I;
    if (disableFiq) cpsr_ |= F;
    r_[15] = vector;
}

unsigned Arm7::step() {
    if (fiq_ && !(cpsr_ & F)) {
        exception(FIQ, 0x1c, r_[15] + 4, true);
        return 3;
    }
    const uint32_t addr = r_[15];
    r_[15] = addr + 4;
    ++instructions;
    // The compiled sound driver (IB15): the instruction at addr, specialized at build time.
    unsigned cycles = 0;
    if (compiled_ && compiled_(*this, addr, cycles)) return cycles;
    return fallback(addr);
}

unsigned Arm7::fallback(uint32_t addr) {
    const uint32_t instr = bus_.read32(addr);
    if (coverage) {
        const uint32_t i = (addr & 0x1fffff) >> 2;
        if (coverage->seen.size() <= i) { coverage->seen.resize(i + 1); coverage->first.resize(i + 1); }
        if (!coverage->seen[i]) { coverage->seen[i] = 1; coverage->first[i] = instr; }
        else if (coverage->first[i] != instr) ++coverage->changed;
    }
    ++interpreted;
    return execute(addr, instr);
}

} // namespace ib::aica
