// SPDX-License-Identifier: MIT
// The SDK's timer functions (USA edition), over the native timer service.
#include "sdk_us.hpp"

namespace ib::sdk {
namespace {
using boot::HybridMachine;

// 8c0e01c4: starts channel 0 (TOCR = 0, TSTR &= ~1, TCR0 = 2, TCOR0 = TCNT0 = -1, TSTR |= 1).
// Leaves r0 = the start bits read back | 1, and the register addresses it used in r1-r5.
unsigned timerStart(HybridMachine& m) {
    auto& s = m.state;
    const uint8_t before = m.bus.timerStartBits();
    m.bus.timerStartChannel0();
    s.r[0] = uint32_t(int32_t(int8_t(uint8_t((before & 0xfe) | 1))));
    s.r[1] = 0xffd80010u;
    s.r[2] = 0xffd8000cu;
    s.r[3] = 0xffd80008u;
    s.r[4] = 0xffd80004u;
    s.r[5] = 0xffffffffu;
    s.pc = s.pr;
    return 1;
}

// 8c0e01ea: ticks since the start: 0xffffffff - TCNT0 (r2 = the counter address, r3 = the count).
unsigned timerCount(HybridMachine& m) {
    auto& s = m.state;
    const uint32_t count = m.bus.timerCount0();
    s.r[2] = 0xffd8000cu;
    s.r[3] = count;
    s.r[0] = 0xffffffffu - count;
    s.pc = s.pr;
    return 1;
}
} // namespace

void installTimer(HybridMachine& m) {
    m.replace(0x8c0e01c4, &timerStart);
    m.replace(0x8c0e01ea, &timerCount);
}

void installUs(HybridMachine& m) {
    installTimer(m);
    installG2(m);
    installG2Copy(m);
    installMaple(m);
}

} // namespace ib::sdk
