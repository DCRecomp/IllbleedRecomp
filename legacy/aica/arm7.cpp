// SPDX-License-Identifier: MIT
#include "arm7.hpp"

#include <bit>

namespace ib::aica {
namespace {
uint32_t ror(uint32_t v, unsigned n) { n &= 31; return n ? (v >> n) | (v << (32 - n)) : v; }
}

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

bool Arm7::condition(uint32_t c) const {
    const bool n = cpsr_ & N, z = cpsr_ & Z, cy = cpsr_ & C, v = cpsr_ & V;
    switch (c) {
    case 0: return z;
    case 1: return !z;
    case 2: return cy;
    case 3: return !cy;
    case 4: return n;
    case 5: return !n;
    case 6: return v;
    case 7: return !v;
    case 8: return cy && !z;
    case 9: return !cy || z;
    case 10: return n == v;
    case 11: return n != v;
    case 12: return !z && n == v;
    case 13: return z || n != v;
    case 14: return true;
    default: return false;
    }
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

uint32_t Arm7::load32(uint32_t a) { return ror(read32(a & ~3u), (a & 3) * 8); }

unsigned Arm7::step() {
    if (fiq_ && !(cpsr_ & F)) {
        exception(FIQ, 0x1c, r_[15] + 4, true);
        return 3;
    }
    const uint32_t addr = r_[15];
    const uint32_t instr = read32(addr);
    r_[15] = addr + 4;
    ++instructions;
    if (!condition(instr >> 28)) return 1;
    // Loads, stores, block transfers and branches first: they are most of the driver,
    // and none of the encodings below has bits 26-27 set.
    if (!(instr & 0x0c000000)) {
        if ((instr & 0x02000090) != 0x00000090 && (instr & 0x01900000) != 0x01000000) return dataProcessing(instr);
    } else return transfer(instr, addr);
    if ((instr & 0x0fc000f0) == 0x00000090) return multiply(instr);
    if ((instr & 0x0f8000f0) == 0x00800090) return multiplyLong(instr);
    if ((instr & 0x0fb00ff0) == 0x01000090) { // SWP / SWPB
        const unsigned rn = (instr >> 16) & 15, rd = (instr >> 12) & 15, rm = instr & 15;
        const uint32_t a = r_[rn], src = r_[rm];
        if (instr & (1u << 22)) { const uint8_t old = read8(a); write8(a, uint8_t(src)); r_[rd] = old; }
        else { const uint32_t old = load32(a); write32(a & ~3u, src); r_[rd] = old; }
        return 4;
    }
    if ((instr & 0x0e000090) == 0x00000090 && (instr & 0x60)) return halfwordTransfer(instr);
    if ((instr & 0x0fbf0fff) == 0x010f0000) { // MRS
        r_[(instr >> 12) & 15] = instr & (1u << 22) ? spsr_ : cpsr_;
        return 1;
    }
    if ((instr & 0x0fb0fff0) == 0x0120f000 || (instr & 0x0fb0f000) == 0x0320f000) { // MSR
        uint32_t value = instr & (1u << 25) ? ror(instr & 255, ((instr >> 8) & 15) * 2) : r_[instr & 15];
        uint32_t mask = 0;
        if (instr & (1u << 19)) mask |= 0xff000000u;
        if (instr & (1u << 16)) mask |= 0x000000ffu;
        if ((cpsr_ & 0x1f) == USR) mask &= 0xff000000u;
        if (instr & (1u << 22)) spsr_ = (spsr_ & ~mask) | (value & mask);
        else setCpsr((cpsr_ & ~mask) | (value & mask));
        return 1;
    }
    return dataProcessing(instr);
}

unsigned Arm7::transfer(uint32_t instr, uint32_t addr) {
    switch ((instr >> 25) & 7) {
    case 2: case 3:
        if ((instr & 0x02000010) == 0x02000010) { // undefined media space
            ++undefined;
            exception(UND, 0x04, r_[15], false);
            return 3;
        }
        return singleTransfer(instr);
    case 4: return blockTransfer(instr);
    case 5: {
        int32_t offset = int32_t(instr << 8) >> 6;
        if (instr & (1u << 24)) r_[14] = r_[15];
        r_[15] = uint32_t(int32_t(addr + 8) + offset);
        return 3;
    }
    case 7:
        if (instr & (1u << 24)) { exception(SVC, 0x08, r_[15], false); return 3; }
        [[fallthrough]];
    default:
        ++undefined;
        exception(UND, 0x04, r_[15], false);
        return 3;
    }
}

uint32_t Arm7::shifter(uint32_t instr, bool& carry, unsigned& cycles) {
    carry = cpsr_ & C;
    if (instr & (1u << 25)) {
        const unsigned rot = ((instr >> 8) & 15) * 2;
        const uint32_t v = ror(instr & 255, rot);
        if (rot) carry = v >> 31;
        return v;
    }
    const unsigned rm = instr & 15, type = (instr >> 5) & 3;
    const bool byReg = instr & 16;
    uint32_t v = reg(rm, byReg ? 12 : 8);
    unsigned amount;
    if (byReg) { amount = r_[(instr >> 8) & 15] & 255; ++cycles; }
    else amount = (instr >> 7) & 31;
    switch (type) {
    case 0: // LSL
        if (amount == 0) return v;
        if (amount < 32) { carry = (v >> (32 - amount)) & 1; return v << amount; }
        carry = amount == 32 ? (v & 1) : false;
        return 0;
    case 1: // LSR
        if (!byReg && amount == 0) amount = 32;
        if (amount == 0) return v;
        if (amount < 32) { carry = (v >> (amount - 1)) & 1; return v >> amount; }
        carry = amount == 32 ? (v >> 31) : false;
        return 0;
    case 2: // ASR
        if (!byReg && amount == 0) amount = 32;
        if (amount == 0) return v;
        if (amount < 32) { carry = (v >> (amount - 1)) & 1; return uint32_t(int32_t(v) >> amount); }
        carry = v >> 31;
        return carry ? 0xffffffffu : 0;
    default: // ROR / RRX
        if (!byReg && amount == 0) {
            const uint32_t out = (uint32_t(carry) << 31) | (v >> 1);
            carry = v & 1;
            return out;
        }
        if (amount == 0) return v;
        if ((amount & 31) == 0) { carry = v >> 31; return v; }
        v = ror(v, amount);
        carry = v >> 31;
        return v;
    }
}

unsigned Arm7::dataProcessing(uint32_t instr) {
    unsigned cycles = 1;
    bool carry;
    const uint32_t op2 = shifter(instr, carry, cycles);
    const unsigned op = (instr >> 21) & 15, rd = (instr >> 12) & 15;
    const bool s = instr & (1u << 20);
    const uint32_t a = reg((instr >> 16) & 15, (instr & 0x02000010) == 0x10 ? 12 : 8);
    uint64_t wide = 0;
    uint32_t result = 0;
    bool arithmetic = false, overflow = false, cout = carry;
    const uint32_t cin = (cpsr_ & C) ? 1 : 0;
    auto add = [&](uint32_t x, uint32_t y, uint32_t c) {
        wide = uint64_t(x) + y + c;
        result = uint32_t(wide);
        cout = wide >> 32;
        overflow = (~(x ^ y) & (x ^ result)) >> 31;
        arithmetic = true;
    };
    switch (op) {
    case 0: case 8: result = a & op2; break;
    case 1: case 9: result = a ^ op2; break;
    case 2: case 10: add(a, ~op2, 1); break;
    case 3: add(op2, ~a, 1); break;
    case 4: case 11: add(a, op2, 0); break;
    case 5: add(a, op2, cin); break;
    case 6: add(a, ~op2, cin); break;
    case 7: add(op2, ~a, cin); break;
    case 12: result = a | op2; break;
    case 13: result = op2; break;
    case 14: result = a & ~op2; break;
    default: result = ~op2; break;
    }
    const bool test = op >= 8 && op <= 11;
    if (s) {
        if (rd == 15 && !test) {
            setCpsr(spsr_);
        } else {
            uint32_t f = cpsr_ & ~(N | Z | C | V);
            if (result >> 31) f |= N;
            if (result == 0) f |= Z;
            if (cout) f |= C;
            if (arithmetic ? overflow : (cpsr_ & V)) f |= V;
            cpsr_ = f;
        }
    }
    if (!test) {
        if (rd == 15) { r_[15] = result & ~3u; cycles += 2; }
        else r_[rd] = result;
    }
    return cycles;
}

unsigned Arm7::singleTransfer(uint32_t instr) {
    const bool reg = instr & (1u << 25), pre = instr & (1u << 24), up = instr & (1u << 23);
    const bool byte = instr & (1u << 22), wb = instr & (1u << 21), load = instr & (1u << 20);
    const unsigned rn = (instr >> 16) & 15, rd = (instr >> 12) & 15;
    uint32_t offset;
    if (reg) { bool c; unsigned cy = 0; offset = shifter(instr & ~(1u << 25) & ~16u, c, cy); }
    else offset = instr & 0xfff;
    const uint32_t base = this->reg(rn);
    const uint32_t moved = up ? base + offset : base - offset;
    const uint32_t a = pre ? moved : base;
    if (load) {
        const uint32_t v = byte ? read8(a) : load32(a);
        if (!pre || wb) r_[rn] = moved;
        if (rd == 15) { r_[15] = v & ~3u; return 5; }
        r_[rd] = v;
        return 3;
    }
    const uint32_t v = this->reg(rd, 12);
    if (byte) write8(a, uint8_t(v));
    else write32(a & ~3u, v);
    if (!pre || wb) r_[rn] = moved;
    return 2;
}

unsigned Arm7::halfwordTransfer(uint32_t instr) {
    const bool pre = instr & (1u << 24), up = instr & (1u << 23), imm = instr & (1u << 22);
    const bool wb = instr & (1u << 21), load = instr & (1u << 20);
    const unsigned rn = (instr >> 16) & 15, rd = (instr >> 12) & 15, sh = (instr >> 5) & 3;
    const uint32_t offset = imm ? (((instr >> 4) & 0xf0) | (instr & 15)) : r_[instr & 15];
    const uint32_t base = reg(rn);
    const uint32_t moved = up ? base + offset : base - offset;
    const uint32_t a = pre ? moved : base;
    if (load) {
        uint32_t v;
        if (sh == 1) v = bus_.read16(a & ~1u);
        else if (sh == 2) v = uint32_t(int32_t(int8_t(read8(a))));
        else v = uint32_t(int32_t(int16_t(bus_.read16(a & ~1u))));
        if (!pre || wb) r_[rn] = moved;
        if (rd == 15) r_[15] = v & ~3u; else r_[rd] = v;
        return 3;
    }
    if (sh == 1) bus_.write16(a & ~1u, uint16_t(reg(rd, 12)));
    if (!pre || wb) r_[rn] = moved;
    return 2;
}

unsigned Arm7::blockTransfer(uint32_t instr) {
    const bool pre = instr & (1u << 24), up = instr & (1u << 23), user = instr & (1u << 22);
    const bool wb = instr & (1u << 21), load = instr & (1u << 20);
    const unsigned rn = (instr >> 16) & 15;
    const uint32_t list = instr & 0xffff;
    const unsigned count = list ? unsigned(std::popcount(list)) : 16;
    const uint32_t base = r_[rn];
    uint32_t start = up ? base : base - 4 * count;
    if (pre == up) start += 4;
    const uint32_t final = up ? base + 4 * count : base - 4 * count;
    // S bit without PC in a load, or any store: transfer user-bank registers.
    const bool userBank = user && !(load && (list & 0x8000));
    const uint32_t mode = cpsr_ & 0x1f;
    if (userBank) setMode(USR);
    uint32_t a = start;
    if (load) {
        if (wb) r_[rn] = final;
        for (unsigned i = 0; i < 16; ++i) {
            if (!(list & (1u << i))) continue;
            const uint32_t v = read32(a & ~3u);
            a += 4;
            if (i == 15) {
                r_[15] = v & ~3u;
                if (user) setCpsr(spsr_);
            } else r_[i] = v;
        }
    } else {
        bool first = true;
        for (unsigned i = 0; i < 16; ++i) {
            if (!(list & (1u << i))) continue;
            uint32_t v = i == 15 ? r_[15] + 8 : r_[i];
            if (i == rn && !first && wb) v = final;
            write32(a & ~3u, v);
            a += 4;
            first = false;
        }
        if (wb) r_[rn] = final;
    }
    if (userBank) setMode(mode);
    return count + 2;
}

unsigned Arm7::multiply(uint32_t instr) {
    const unsigned rd = (instr >> 16) & 15, rn = (instr >> 12) & 15, rs = (instr >> 8) & 15, rm = instr & 15;
    uint32_t result = r_[rm] * r_[rs];
    if (instr & (1u << 21)) result += r_[rn];
    r_[rd] = result;
    if (instr & (1u << 20)) {
        cpsr_ = (cpsr_ & ~(N | Z)) | (result >> 31 ? N : 0) | (result ? 0 : Z);
    }
    return 3;
}

unsigned Arm7::multiplyLong(uint32_t instr) {
    const unsigned hi = (instr >> 16) & 15, lo = (instr >> 12) & 15, rs = (instr >> 8) & 15, rm = instr & 15;
    const bool sign = instr & (1u << 22), acc = instr & (1u << 21);
    uint64_t result = sign ? uint64_t(int64_t(int32_t(r_[rm])) * int64_t(int32_t(r_[rs])))
                           : uint64_t(r_[rm]) * r_[rs];
    if (acc) result += (uint64_t(r_[hi]) << 32) | r_[lo];
    r_[lo] = uint32_t(result);
    r_[hi] = uint32_t(result >> 32);
    if (instr & (1u << 20)) {
        cpsr_ = (cpsr_ & ~(N | Z)) | (result >> 63 ? N : 0) | (result ? 0 : Z);
    }
    return 4;
}

} // namespace ib::aica
