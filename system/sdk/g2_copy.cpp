// SPDX-License-Identifier: MIT
// The SDK's G2 copy functions (USA edition): read from and write to the G2 area (sound RAM,
// sound registers, clock, bus probes) through the native sound area service, with the same
// suspension of the G2 DMA, FIFO waits, registers, stack words and block boundaries as the
// compiled functions. Block starts are the original addresses (see the comments).
#include "guest.hpp"
#include "sdk_us.hpp"

namespace ib::sdk {
namespace {
using boot::HybridMachine;
constexpr uint32_t kG2State = 0x8c1588f4;

bool inG2Area(uint32_t a) {
    const uint32_t p = a & 0x1fffffffu;
    return p >= 0x00600000u && p < 0x02000000u;
}
uint32_t load(Guest& g, uint32_t a, unsigned w) {
    if (inG2Area(a)) return g.m.bus.soundAreaRead(a, w);
    return w == 1 ? uint32_t(int32_t(int8_t(g.rd8(a)))) : w == 2 ? uint32_t(int32_t(int16_t(g.rd16(a)))) : g.rd32(a);
}
void store(Guest& g, uint32_t a, unsigned w, uint32_t v) {
    if (inG2Area(a)) { g.m.bus.soundAreaWrite(a, w, v); return; }
    if (w == 1) g.wr8(a, uint8_t(v)); else if (w == 2) g.wr16(a, uint16_t(v)); else g.wr32(a, v);
}
// Sign-extends a G2 load as mov.b / mov.w do.
uint32_t extend(uint32_t v, unsigned w) {
    return w == 1 ? uint32_t(int32_t(int8_t(v))) : w == 2 ? uint32_t(int32_t(int16_t(v))) : v;
}

// The stride selector of the copies: mode 0 -> 0, 1 -> +1, 2 -> -1, other -> register kept.
// `at` is the first block of the compare chain (c74 for the source, c96 for the destination of
// 8c0dfc3c); the register and T change before each block boundary, as in the compiled code.
// Returns the address the chain ends at when it falls into the next block (mode 2), else 0.
uint32_t stride(Guest& g, uint32_t mode, unsigned reg, uint32_t at, bool source) {
    auto& m = g.m;
    // Offsets in the chain: the three compares, the targets of modes 0, 1, 2 and the join.
    const uint32_t first = source ? at + 0x0c : at + 0x06, second = first + 4, other = first + 8;
    const uint32_t t0 = other + 4, t1 = t0 + 4, t2 = t1 + 4, join = source ? at + 0x22 : at + 0x1c;
    g.s.set_t(mode == 0);
    if (mode == 0) { m.boundary(t0); g.r(reg) = 0; m.boundary(join); return 0; }
    m.boundary(first);
    g.s.set_t(mode == 1);
    if (mode == 1) { m.boundary(t1); g.r(reg) = 1; m.boundary(join); return 0; }
    m.boundary(second);
    g.s.set_t(mode == 2);
    if (mode == 2) { m.boundary(t2); g.r(reg) = 0xffffffffu; return t2; } // t2 falls into what follows
    m.boundary(other);
    m.boundary(join);
    return 0;
}

// 8c0dfc3c: G2 read. r4 = source, r5 = destination, r6 = unit (1, 2, 4), r7 = count,
// stack +36 / +40 (after the frame) = source / destination stride modes. Returns 0.
unsigned g2Read(HybridMachine& m) {
    Guest g(m);
    g.push(g.r(14)); g.push(g.r(13)); g.push(g.r(12)); g.push(g.r(11)); g.push(g.r(10)); g.push(g.r(9));
    g.push(g.s.pr);
    g.r(15) -= 8;
    g.r(3) = kG2State;
    g.r(9) = g.r(5);
    g.r(1) = 0xd4;
    g.r(10) = g.r(4);
    g.wr32(g.r(15), g.r(6));
    g.r(0) = g.rd32(g.rd32(kG2State) + 0xd4);
    const bool critical = g.r(0) == 1;
    g.s.set_t(critical);
    g.r(14) = g.r(7);
    if (critical) {
        m.boundary(0x8c0dfc60u);
        g.r(0) = g.imask();
        g.r(3) = 0xffffff0fu;
        g.wr32(g.r(15) + 4, g.r(0));
        g.enterCritical();
    } else {
        m.boundary(0x8c0dfc74u);
    }
    // c74: the source stride (r11 = 0 in the first branch's slot).
    g.r(0) = g.rd32(g.r(15) + 36);
    g.r(5) = 1;
    g.r(4) = 0xffffffffu;
    g.r(11) = 0;
    stride(g, g.r(0), 12, 0x8c0dfc74u, true);
    // c96: the destination stride.
    g.r(0) = g.rd32(g.r(15) + 40);
    stride(g, g.r(0), 13, 0x8c0dfc96u, false);
    // cb2: suspend the G2 DMA, wait for the FIFO.
    g.r(2) = 0x8c104c9cu;
    g.s.pr = 0x8c0dfcb8u;
    m.callGuest(0x8c104c9cu, 0x8c0dfcb8u);
    g.r(3) = 0x8c104ce0u;
    m.callGuest(0x8c104ce0u, 0x8c0dfcbeu);
    // cbe: the sound area needs the second FIFO.
    g.r(4) = g.r(10) & 0x1fffffffu;
    g.r(2) = 0x00700000u;
    g.s.set_t(g.r(4) >= g.r(2));
    if (g.r(4) >= g.r(2)) {
        m.boundary(0x8c0dfcc8u);
        g.r(1) = 0x01000000u;
        g.s.set_t(g.r(4) > g.r(1));
        if (g.r(4) > g.r(1)) {
            m.boundary(0x8c0dfcd4u);
        } else {
            m.boundary(0x8c0dfcceu);
            g.r(2) = 0x8c104a34u;
            m.callGuest(0x8c104a34u, 0x8c0dfcd4u);
        }
    } else {
        m.boundary(0x8c0dfcd4u);
    }
    // cd4: by unit size.
    g.r(0) = g.rd32(g.r(15));
    const uint32_t unit = g.r(0);
    auto copyLoop = [&](unsigned w, uint32_t head, uint32_t loop, uint32_t tail, bool swapped) {
        // head: count check; loop: one unit per block; tail: bra d64 (none for the long copy).
        g.s.set_t(int32_t(g.r(14)) > 0);
        const bool any = int32_t(g.r(14)) > 0;
        g.r(4) = g.r(11);
        if (!any) { m.boundary(0x8c0dfd64u); return; }
        m.boundary(loop);
        const uint32_t srcStep = g.r(swapped ? 7 : (w == 1 ? 12 : 7)), dstStep = g.r(13);
        for (;;) {
            const uint32_t from = swapped ? g.r(6) : g.r(5), to = swapped ? g.r(5) : g.r(6);
            g.r(2) = extend(load(g, from, w), w);
            g.r(4) += 1;
            const bool done = int32_t(g.r(4)) >= int32_t(g.r(14));
            g.s.set_t(done);
            if (swapped) g.r(6) += srcStep; else g.r(5) += srcStep;
            store(g, to, w, g.r(2));
            if (swapped) g.r(5) += dstStep; else g.r(6) += dstStep;
            if (done) break;
            m.boundary(loop);
        }
        if (tail) { m.boundary(tail); m.boundary(0x8c0dfd64u); } else m.boundary(0x8c0dfd64u);
    };
    g.s.set_t(unit == 1);
    if (unit == 1) {
        m.boundary(0x8c0dfce6u);
        g.r(5) = g.r(10);
        g.r(6) = g.r(9);
        copyLoop(1, 0x8c0dfce6u, 0x8c0dfcf0u, 0x8c0dfcfeu, false);
    } else {
        m.boundary(0x8c0dfcdau);
        g.s.set_t(unit == 2);
        if (unit == 2) {
            m.boundary(0x8c0dfd24u);
            g.r(7) = g.r(12) << 1;
            g.r(13) <<= 1;
            g.r(5) = g.r(10);
            g.r(6) = g.r(9);
            copyLoop(2, 0x8c0dfd24u, 0x8c0dfd34u, 0x8c0dfd42u, false);
        } else {
            m.boundary(0x8c0dfcdeu);
            g.s.set_t(unit == 4);
            if (unit == 4) {
                m.boundary(0x8c0dfd46u);
                g.r(7) = g.r(12) << 2;
                g.r(5) = g.r(9);
                g.r(6) = g.r(10);
                g.r(13) <<= 2;
                copyLoop(4, 0x8c0dfd46u, 0x8c0dfd56u, 0, true);
            } else {
                m.boundary(0x8c0dfce2u);
                m.boundary(0x8c0dfd64u);
            }
        }
    }
    // d64: resume the G2 DMA.
    g.r(3) = 0x8c104bf4u;
    m.callGuest(0x8c104bf4u, 0x8c0dfd6au);
    g.r(3) = kG2State;
    g.r(1) = 0xd4;
    g.r(0) = g.rd32(g.rd32(kG2State) + 0xd4);
    g.s.set_t(g.r(0) == 1);
    if (g.r(0) == 1) {
        m.boundary(0x8c0dfd76u);                    // the bf at d74 ends the block
        g.r(0) = g.rd32(g.r(15) + 4);
        g.r(2) = g.s.sr & 0xffffff0fu;
        g.r(3) = 0xffffff0fu;
        g.leaveCritical(g.r(0));
        g.r(0) = ((g.r(0) & 15) << 4) | g.r(2);
    } else {
        m.boundary(0x8c0dfd88u);
    }
    g.r(0) = 0;
    g.r(15) += 8;
    g.s.pr = g.pop();
    g.r(9) = g.pop(); g.r(10) = g.pop(); g.r(11) = g.pop(); g.r(12) = g.pop(); g.r(13) = g.pop(); g.r(14) = g.pop();
    g.ret();
    return 1;
}

// 8c0dffb0: G2 write. r4 = source (RAM), r5 = destination (G2 area), r6 = unit (1, 2, 4),
// r7 = count, stack +60 / +64 (after the frame) = source / destination stride modes. Every
// 8 units it waits for the FIFO (and for the sound FIFO inside the sound area). Returns 0.
unsigned g2Write(HybridMachine& m) {
    Guest g(m);
    g.push(g.r(14)); g.push(g.r(13)); g.push(g.r(12)); g.push(g.r(11)); g.push(g.r(10)); g.push(g.r(9)); g.push(g.r(8));
    g.push(g.s.pr);
    g.r(15) -= 28;
    const uint32_t sp = g.r(15);
    g.r(3) = kG2State;
    g.r(1) = 0xd4;
    g.wr32(sp + 20, g.r(4));
    g.wr32(sp, g.r(5));
    g.wr32(sp + 4, g.r(6));
    g.r(0) = g.rd32(g.rd32(kG2State) + 0xd4);
    const bool critical = g.r(0) == 1;
    g.s.set_t(critical);
    g.r(9) = g.r(7);
    if (critical) {
        m.boundary(0x8c0dffd6u);
        g.r(0) = g.imask();
        g.wr32(sp + 24, g.r(0));
        g.r(3) = 0xffffff0fu;
        g.enterCritical();
        g.r(0) = g.s.sr;
    } else {
        m.boundary(0x8c0dffeau);
    }
    // ffea: the source stride, kept at sp+16 (the branch targets are in the next page).
    g.r(0) = g.rd32(sp + 60);
    g.r(5) = 1;
    g.r(4) = 0xffffffffu;
    const uint32_t srcMode = g.r(0);
    g.s.set_t(srcMode == 0);
    if (srcMode == 0) {
        m.boundary(0x8c0e0000u);
        g.r(3) = 0;
        g.wr32(sp + 16, 0);
        m.boundary(0x8c0e000cu);
    } else {
        m.boundary(0x8c0dfff4u);
        g.s.set_t(srcMode == 1);
        if (srcMode == 1) {
            m.boundary(0x8c0e0006u);
            g.wr32(sp + 16, 1);
            m.boundary(0x8c0e000cu);
        } else {
            m.boundary(0x8c0dfff8u);
            g.s.set_t(srcMode == 2);
            if (srcMode == 2) {
                m.boundary(0x8c0e000au);
                g.wr32(sp + 16, 0xffffffffu); // e00a falls into e00c
            } else {
                m.boundary(0x8c0dfffcu);
                m.boundary(0x8c0e000cu);
            }
        }
    }
    // e00c: the destination stride, in r8.
    g.r(0) = g.rd32(sp + 64);
    const uint32_t dstMode = g.r(0);
    g.s.set_t(dstMode == 0);
    if (dstMode == 0) {
        m.boundary(0x8c0e0020u);
        g.r(8) = 0;
        m.boundary(0x8c0e002au);
    } else {
        m.boundary(0x8c0e0014u);
        g.s.set_t(dstMode == 1);
        if (dstMode == 1) {
            m.boundary(0x8c0e0024u);
            g.r(8) = 1;
            m.boundary(0x8c0e002au);
        } else {
            m.boundary(0x8c0e0018u);
            g.s.set_t(dstMode == 2);
            if (dstMode == 2) {
                m.boundary(0x8c0e0028u);
                g.r(8) = 0xffffffffu; // e028 falls into e02a
            } else {
                m.boundary(0x8c0e001cu);
                m.boundary(0x8c0e002au);
            }
        }
    }
    // e02a: suspend the G2 DMA, wait for the FIFO.
    g.r(2) = 0x8c104c9cu;
    m.callGuest(0x8c104c9cu, 0x8c0e0030u);
    g.r(11) = 0x8c104ce0u;
    m.callGuest(0x8c104ce0u, 0x8c0e0036u);
    // e036: by unit size.
    g.r(0) = g.rd32(sp + 4);
    g.r(14) = 0x00700000u;
    g.r(10) = 0x8c104a34u;
    g.r(13) = 0x1fffffffu;
    g.r(12) = 7;
    const uint32_t unit = g.r(0);
    // One unit per pass: waits on every 8th unit, then the copy (index at sp, pointers and steps
    // in the frame as the compiled code keeps them).
    auto waits = [&](uint32_t passBlock, uint32_t afterFirst, uint32_t inner, uint32_t skip, uint32_t second, uint32_t third,
                     bool byteMode) {
        // passBlock: the block of the "index & 7" test; skip: the copy block.
        g.r(byteMode ? 2 : 3) = g.rd32(sp);
        const bool skipWait = (g.r(byteMode ? 2 : 3) & g.r(12)) != 0;
        g.s.set_t(!skipWait);
        if (skipWait) { m.boundary(skip); return; }
        m.boundary(afterFirst);
        uint32_t dst = 0;
        if (byteMode) {
            g.r(1) = g.rd32(sp + 4) & g.r(13);
            g.wr32(sp + 8, g.r(1));
            m.callGuest(g.r(11), inner);
            g.r(3) = g.rd32(sp + 8);
            dst = g.r(3);
        } else {
            g.r(8) = g.rd32(sp + 4) & g.r(13);
            m.callGuest(g.r(11), inner);
            dst = g.r(8);
        }
        g.s.set_t(dst >= g.r(14));
        if (dst < g.r(14)) { m.boundary(skip); return; }
        m.boundary(second);
        if (byteMode) { g.r(2) = g.rd32(sp + 8); g.r(1) = 0x01000000u; }
        else g.r(2) = 0x01000000u;
        g.s.set_t(dst > 0x01000000u);
        if (dst > 0x01000000u) { m.boundary(skip); return; }
        m.boundary(third);
        m.callGuest(g.r(10), skip);
        (void)passBlock;
    };
    g.s.set_t(unit == 1);
    if (unit == 1) {
        m.boundary(0x8c0e006cu);
        g.r(3) = g.rd32(sp);
        g.s.set_t(int32_t(g.r(9)) > 0);
        g.wr32(sp + 4, g.r(3));
        g.r(3) = 0;
        g.r(2) = g.rd32(sp + 20);
        g.wr32(sp + 12, g.r(2));
        g.wr32(sp, 0);
        if (int32_t(g.r(9)) > 0) {
            m.boundary(0x8c0e0080u);
            for (;;) {
                waits(0x8c0e0080u, 0x8c0e0086u, 0x8c0e008eu, 0x8c0e00a0u, 0x8c0e0094u, 0x8c0e009cu, true);
                // e0a0: one byte.
                g.r(2) = g.rd32(sp + 12);
                g.r(3) = g.rd32(sp + 4);
                g.r(1) = extend(load(g, g.r(2), 1), 1);
                store(g, g.r(3), 1, g.r(1));
                g.r(2) = g.rd32(sp + 12);
                g.r(3) = g.rd32(sp + 16);
                g.r(2) += g.r(3);
                g.wr32(sp + 12, g.r(2));
                g.r(1) = g.rd32(sp + 4) + g.r(8);
                g.wr32(sp + 4, g.r(1));
                g.r(3) = g.rd32(sp) + 1;
                const bool done = int32_t(g.r(3)) >= int32_t(g.r(9));
                g.s.set_t(done);
                g.wr32(sp, g.r(3));
                if (done) break;
                m.boundary(0x8c0e0080u);
            }
            m.boundary(0x8c0e00c0u);
            m.boundary(0x8c0e017au);
        } else {
            m.boundary(0x8c0e007cu);
            m.boundary(0x8c0e017au);
        }
    } else {
        m.boundary(0x8c0e0044u);
        g.s.set_t(unit == 2);
        const bool word = unit == 2;
        if (!word) {
            m.boundary(0x8c0e0048u);
            g.s.set_t(unit == 4);
        }
        if (word || unit == 4) {
            const unsigned w = word ? 2 : 4;
            m.boundary(word ? 0x8c0e00c4u : 0x8c0e0124u);
            if (word) {
                g.r(2) = g.rd32(sp);
                g.wr32(sp + 4, g.r(2));
                g.r(2) = 0;
                g.r(3) = g.rd32(sp + 20);
                g.wr32(sp + 8, g.r(3));
                g.wr32(sp, 0);
                g.r(3) = g.rd32(sp + 16) << 1;
                g.r(8) <<= 1;
            } else {
                g.r(2) = g.rd32(sp);
                g.r(8) <<= 2;
                g.wr32(sp + 4, g.r(2));
                g.r(2) = 0;
                g.r(3) = g.rd32(sp + 20);
                g.wr32(sp + 8, g.r(3));
                g.wr32(sp, 0);
                g.r(3) = g.rd32(sp + 16) << 2;
            }
            g.s.set_t(int32_t(g.r(9)) > 0);
            g.wr32(sp + 12, g.r(3));
            g.wr32(sp + 16, g.r(8));
            const uint32_t loop = word ? 0x8c0e00deu : 0x8c0e013eu;
            if (int32_t(g.r(9)) > 0) {
                m.boundary(loop);
                for (;;) {
                    if (word) waits(loop, 0x8c0e00e4u, 0x8c0e00eau, 0x8c0e00f8u, 0x8c0e00eeu, 0x8c0e00f4u, false);
                    else waits(loop, 0x8c0e0144u, 0x8c0e014au, 0x8c0e0158u, 0x8c0e014eu, 0x8c0e0154u, false);
                    // One unit (the word copy crosses the page at e100).
                    g.r(3) = g.rd32(sp + 8);
                    g.r(1) = g.rd32(sp + 4);
                    g.r(2) = extend(load(g, g.r(3), w), w);
                    store(g, g.r(1), w, g.r(2));
                    if (word) m.boundary(0x8c0e0100u);
                    g.r(1) = g.rd32(sp + 8);
                    g.r(3) = g.rd32(sp + 12);
                    g.r(1) += g.r(3);
                    g.wr32(sp + 8, g.r(1));
                    g.r(0) = g.rd32(sp + 4);
                    g.r(2) = g.rd32(sp + 16);
                    g.r(0) += g.r(2);
                    g.wr32(sp + 4, g.r(0));
                    g.r(3) = g.rd32(sp) + 1;
                    const bool done = int32_t(g.r(3)) >= int32_t(g.r(9));
                    g.s.set_t(done);
                    g.wr32(sp, g.r(3));
                    if (done) break;
                    m.boundary(loop);
                }
                if (word) { m.boundary(0x8c0e011au); m.boundary(0x8c0e017au); }
                else m.boundary(0x8c0e017au);
            } else {
                m.boundary(0x8c0e017au);
            }
        } else {
            m.boundary(0x8c0e004cu);
            m.boundary(0x8c0e017au);
        }
    }
    // e17a: resume the G2 DMA.
    g.r(2) = 0x8c104bf4u;
    m.callGuest(0x8c104bf4u, 0x8c0e0180u);
    g.r(3) = kG2State;
    g.r(1) = 0xd4;
    g.r(0) = g.rd32(g.rd32(kG2State) + 0xd4);
    g.s.set_t(g.r(0) == 1);
    if (g.r(0) == 1) {
        m.boundary(0x8c0e018cu);
        g.r(0) = g.rd32(sp + 24);
        g.r(2) = g.s.sr & 0xffffff0fu;
        g.r(3) = 0xffffff0fu;
        g.leaveCritical(g.r(0));
        g.r(0) = ((g.r(0) & 15) << 4) | g.r(2);
    } else {
        m.boundary(0x8c0e019eu);
    }
    g.r(0) = 0;
    g.r(15) += 28;
    g.s.pr = g.pop();
    g.r(8) = g.pop(); g.r(9) = g.pop(); g.r(10) = g.pop(); g.r(11) = g.pop(); g.r(12) = g.pop(); g.r(13) = g.pop();
    g.r(14) = g.pop();
    g.ret();
    return 1;
}
} // namespace

void installG2Copy(HybridMachine& m) {
    m.replace(0x8c0dfc3c, &g2Read);
    m.replace(0x8c0dffb0, &g2Write);
}

} // namespace ib::sdk
