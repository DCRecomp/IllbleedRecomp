// SPDX-License-Identifier: MIT
// The SDK's Maple driver functions (USA edition) over the native Maple service: the start of
// a transfer, the busy check with the driver lock, and the initialisation. Registers, stack
// words, T, MACL and block boundaries as in the compiled functions; the driver's state stays in
// its RAM structure ([8c207dc8]).
#include "guest.hpp"
#include "sdk_us.hpp"

namespace ib::sdk {
namespace {
using boot::HybridMachine;
constexpr uint32_t kMapleState = 0x8c207dc8, kMapleLock = 0x8c106958, kRegisters = 0x10f4;

uint32_t state(Guest& g) { return g.rd32(kMapleState); }
// The register block the driver keeps in its state: the Maple block of the console.
void checkBlock(Guest& g) {
    const uint32_t block = g.rd32(state(g) + kRegisters);
    if ((block & 0x1fffffffu) != 0x005f6c00u) unexpected("Maple register block", block);
}
// tas.b @a: T = (byte == 0), then bit 7 set.
bool testAndSet(Guest& g, uint32_t a) {
    const uint8_t v = g.rd8(a);
    g.wr8(a, uint8_t(v | 0x80));
    return v == 0;
}

// 8c105316: 0 when the driver is idle and its lock was free (the lock is taken), -3 when the
// driver is not set up, -1 while a transfer runs, -2 when the lock is held (an error message is
// printed by the compiled 8c1054b4).
unsigned check(HybridMachine& m) {
    Guest g(m);
    g.r(3) = kMapleState;
    g.r(0) = 0xfc0;
    g.push(g.s.pr);
    g.r(4) = state(g);
    g.r(2) = g.rd32(g.r(4) + 0xfc0);
    g.s.set_t(g.r(2) == 0);
    if (g.r(2) != 0) {
        m.boundary(0x8c105324u);
        g.s.pr = g.pop();
        g.r(0) = 0xfffffffdu;
        g.ret();
        return 1;
    }
    m.boundary(0x8c10532au);
    g.r(0) = kRegisters;
    checkBlock(g);
    g.r(3) = g.rd32(g.r(4) + kRegisters);
    g.r(0) = m.bus.mapleStatus();
    g.s.set_t((g.r(0) & 1) == 0);
    if (g.r(0) & 1) {
        m.boundary(0x8c105334u);
        g.s.pr = g.pop();
        g.r(0) = 0xffffffffu;
        g.ret();
        return 1;
    }
    m.boundary(0x8c10533au);
    g.r(3) = kMapleLock;
    g.r(0) = g.rd32(kMapleLock);
    const bool free = testAndSet(g, g.r(0));
    g.s.set_t(free);
    if (!free) {
        m.boundary(0x8c105342u);
        g.r(1) = 0x8c1533d8u;
        g.push(g.r(1));
        g.s.pr = 0x8c105348u;
        m.callGuest(0x8c1054b4u, 0x8c105348u);
        g.r(15) += 4;
        g.s.pr = g.pop();
        g.r(0) = 0xfffffffeu;
        g.ret();
        return 1;
    }
    m.boundary(0x8c105350u);
    g.r(0) = 0;
    g.s.pr = g.pop();
    g.ret();
    return 1;
}

// 8c105146: starts a Maple transfer of the frame list the driver built (compiled 8c105046):
// the system register again when the period changed, the list address, the start; then the
// per-port flags. Returns 0, -3 (not set up), -1 (a transfer runs) or -2 (lock held).
unsigned start(HybridMachine& m) {
    Guest g(m);
    g.push(g.r(14));
    g.r(14) = kMapleState;
    g.push(g.r(13));
    g.r(1) = 0xfc0;
    g.push(g.r(12));
    g.r(12) = 1;
    g.push(g.r(8));
    g.push(g.s.pr);
    g.r(0) = g.rd32(state(g) + 0xfc0);
    g.s.set_t(g.r(0) == 1);
    g.r(13) = 0;
    auto finish = [&](uint32_t result) {
        g.r(0) = result;
        g.s.pr = g.pop();
        g.r(8) = g.pop();
        g.r(12) = g.pop();
        g.r(13) = g.pop();
        g.r(14) = g.pop();
        g.ret();
        return 1u;
    };
    if (g.r(0) != 1) {
        m.boundary(0x8c105160u);
        m.boundary(0x8c10530au);
        return finish(0xfffffffdu);
    }
    m.boundary(0x8c105164u);
    g.r(0) = kRegisters;
    g.r(2) = state(g);
    checkBlock(g);
    g.r(3) = g.rd32(g.r(2) + kRegisters);
    g.r(1) = m.bus.mapleStatus();
    g.s.set_t((g.r(1) & g.r(12)) == 0);
    if (g.r(1) & g.r(12)) {
        m.boundary(0x8c105170u);
        m.boundary(0x8c10530au);
        return finish(0xffffffffu);
    }
    m.boundary(0x8c105194u);
    g.r(3) = kMapleLock;
    g.r(0) = g.rd32(kMapleLock);
    const bool free = testAndSet(g, g.r(0));
    g.s.set_t(free);
    if (!free) {
        m.boundary(0x8c10519cu);
        g.r(1) = 0x8c1533d8u;
        g.push(g.r(1));
        m.callGuest(0x8c1054b4u, 0x8c1051a2u);
        g.r(15) += 4;
        m.boundary(0x8c10530au);
        return finish(0xfffffffeu);
    }
    m.boundary(0x8c1051a8u);
    const uint32_t s = state(g);
    g.r(3) = s;
    g.r(0) = 0xfac;
    g.r(2) = s;
    g.r(1) = g.rd32(s + 0xfac);
    g.r(0) = 0xfb0;
    g.r(3) = g.rd32(s + 0xfb0);
    g.s.set_t(g.r(1) == g.r(3));
    if (g.r(1) != g.r(3)) {
        // The transfer period changed: the system register again, enable off and on.
        m.boundary(0x8c1051b8u);
        g.r(3) = s;
        g.r(0) = 0xfac;
        g.r(2) = s;
        g.r(1) = g.rd32(s + 0xfac);
        g.r(0) = 0xfb0;
        g.wr32(s + 0xfb0, g.r(1));
        g.r(0) = 0xfac;
        g.r(3) = s;
        g.r(2) = g.rd32(s + 0xfac);
        g.s.set_t(g.r(2) == 0);
        if (g.r(2) != 0) {
            m.boundary(0x8c1051ceu);
            g.r(1) = 0x8c15237cu;
            g.r(3) = 0x3e8;
            g.r(0) = g.rd32(0x8c15237cu);
            g.r(2) = s;
            g.s.macl = g.r(3) * g.r(0);
            g.r(3) = 0x8c067888u;
            g.r(1) = g.s.macl;
            g.r(0) = 20;
            m.callGuest(0x8c067888u, 0x8c1051e0u);
            g.r(1) = 0x10c0;
            g.r(0) <<= 16;
            g.r(1) += g.r(2);
            g.wr32(g.r(1), g.r(0));
            m.boundary(0x8c1051f2u);
        } else {
            m.boundary(0x8c1051eau);
            g.r(0) = 0x10c0;
            g.r(2) = 0xc3500000u;
            g.r(3) = s;
            g.wr32(s + 0x10c0, g.r(2));
        }
        // 1f2: enable off, system register (period | the bits at +0x10d0), enable on.
        g.r(0) = kRegisters;
        g.r(3) = s;
        g.r(2) = g.rd32(s + kRegisters);
        m.bus.mapleSet(0x14, g.r(13));
        g.r(3) = s;
        g.r(2) = g.rd32(s + kRegisters);
        g.r(0) = 0x10d0;
        m.boundary(0x8c105200u);                    // page
        g.r(1) = g.r(3);
        g.r(3) = g.rd32(s + 0x10d0);
        g.r(0) = 0x10c0;
        g.r(1) = g.rd32(s + 0x10c0);
        g.r(0) = 0x80;
        g.r(1) |= g.r(3);
        m.bus.mapleSet(0x80, g.r(1));
        g.r(0) = kRegisters;
        g.r(3) = s;
        g.r(2) = g.rd32(s + kRegisters);
        m.bus.mapleSet(0x14, g.r(12));
    } else {
        m.boundary(0x8c105216u);
    }
    m.callGuest(0x8c105046u, 0x8c10521au);         // builds the frame list (bsr)
    // 21a: the list at the current buffer (+0x10a8 + 4 * index at +0x10b8), its bus address.
    g.r(2) = s;
    g.r(1) = s + 0x10b8;
    g.r(3) = s;
    g.r(0) = s;
    g.r(1) = g.rd32(g.r(1));
    g.r(3) = 0x10a8 + g.r(0);
    g.r(1) = (g.r(1) << 2) + g.r(3);
    g.r(0) = g.rd32(g.r(1));
    g.r(1) = 0x10b0 + g.r(2);
    g.r(2) = 0x8c106922u;
    g.wr32(g.r(1), g.r(0));
    g.r(0) = kRegisters;
    g.r(3) = s;
    g.r(1) = 0x10b8;
    g.r(4) = s;
    g.r(8) = g.rd32(s + kRegisters) + 4;
    g.r(1) += g.r(4);
    g.r(0) = s;
    g.r(3) = 0x10a8;
    g.r(4) = g.rd32(g.r(1));
    g.r(3) += g.r(0);
    g.r(4) = (g.r(4) << 2) + g.r(3);
    g.r(4) = g.rd32(g.r(4));
    m.callGuest(0x8c106922u, 0x8c105256u);
    // 256: the list address and the start.
    m.bus.mapleTransfer(g.r(0));
    g.r(0) = kRegisters;
    g.r(3) = s;
    g.r(2) = g.rd32(s + kRegisters);
    g.r(0) = 0xfd8;
    g.r(3) = s;
    g.r(1) = 0x10b8;
    g.wr32(s + 0xfd8, g.r(13));
    g.r(0) = 0x10b8;
    g.r(3) = s;
    g.r(2) = g.rd32(s + 0x10b8) ^ g.r(12);
    g.wr32(s + 0x10b8, g.r(2));
    g.r(3) = s;
    g.r(2) = s;
    g.r(1) += g.r(2);
    g.r(2) = 0x10a8;
    g.r(0) = s;
    g.r(1) = g.rd32(g.r(1));
    g.r(2) += g.r(0);
    g.r(1) = (g.r(1) << 2) + g.r(2);
    g.r(0) = g.rd32(g.r(1));
    g.r(1) = 0xfcc + g.r(3);
    g.wr32(g.r(1), g.r(0));
    g.r(0) = 0x10b4;
    g.r(3) = s;
    g.r(2) = g.rd32(s + 0x10b4) ^ g.r(12);
    g.wr32(s + 0x10b4, g.r(2));
    g.r(0) = 0xfdc;
    g.r(3) = s;
    g.wr32(s + 0xfdc, g.r(13));
    g.r(4) = s + 40;
    g.r(5) = g.r(13);
    g.r(6) = 24;
    m.boundary(0x8c1052f8u);
    // 2f8: the 24 port entries (44 bytes): a port whose flag byte at +0xf90 is set keeps its
    // previous result (+6 -> +7, +24 -> +28) and clears the new one.
    for (;;) {
        const bool done = int32_t(g.r(5)) >= int32_t(g.r(6));
        g.s.set_t(done);
        if (done) { m.boundary(0x8c1052fcu); break; }
        m.boundary(0x8c1052d8u);
        g.r(3) = 0x0f90;
        g.r(0) = s;
        g.r(3) += g.r(0) + g.r(5);
        g.r(2) = uint32_t(int32_t(int8_t(g.rd8(g.r(3)))));
        g.s.set_t(g.r(2) == 0);
        g.r(5) += 1;
        if (g.r(2) == 0) {
            m.boundary(0x8c1052f6u);
        } else {
            m.boundary(0x8c1052e8u);                // the bt/s ends the block either way
            g.r(0) = uint32_t(int32_t(int8_t(g.rd8(g.r(4) + 6))));
            g.wr8(g.r(4) + 7, uint8_t(g.r(0)));
            g.r(0) = g.r(13);
            g.wr8(g.r(4) + 6, uint8_t(g.r(0)));
            g.r(3) = g.rd32(g.r(4) + 24);
            g.wr32(g.r(4) + 28, g.r(3));
            g.wr32(g.r(4) + 24, g.r(0));
        }
        g.r(4) += 44;
    }
    // 2fc: driver idle, lock released.
    g.r(0) = 0xfc0;
    g.r(3) = s;
    m.boundary(0x8c105300u);                        // page
    g.r(2) = kMapleLock;
    g.wr32(s + 0xfc0, g.r(13));
    g.r(0) = g.r(13);
    g.r(3) = g.rd32(kMapleLock);
    g.wr8(g.r(3), uint8_t(g.r(13)));
    g.s.pr = g.pop();
    g.r(8) = g.pop();
    g.r(12) = g.pop();
    g.r(13) = g.pop();
    g.r(14) = g.pop();
    g.ret();
    return 1;
}
} // namespace

void installMaple(HybridMachine& m) {
    m.replace(0x8c105316, &check);
    m.replace(0x8c105146, &start);
}

} // namespace ib::sdk
