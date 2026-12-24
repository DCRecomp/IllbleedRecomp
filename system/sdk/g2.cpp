// SPDX-License-Identifier: MIT
// The SDK's G2 bus functions (USA edition) over the native G2 service: FIFO status, the
// suspension of the G2 DMA channels and the waits on the FIFO. Each replacement leaves the
// registers, the stack words, the T bit and the RAM as the compiled function did, and returns
// its compiled block count (each control transfer ends a block).
#include "guest.hpp"
#include "sdk_us.hpp"

namespace ib::sdk {
namespace {
using boot::HybridMachine;
constexpr uint32_t kG2State = 0x8c1588f4; // pointer to the G2 library's state

// The G2 DMA register block of a channel, as the library computes it ([[kG2State]] + ch * 32).
unsigned channelOf(Guest& g, uint32_t channel, uint32_t& block) {
    block = g.rd32(g.rd32(kG2State)) + channel * 32;
    const uint32_t physical = block & 0x1fffffffu;
    if (physical < 0x005f7800 || physical >= 0x005f7880 || (physical & 31)) unexpected("G2 DMA block", block);
    return (physical - 0x005f7800) / 32;
}

// 8c12fbbc / 8c12fec4: *r4 = (SB_FFST & bit) == 0; returns 0.
unsigned fifoClear(HybridMachine& m, uint32_t bit) {
    Guest g(m);
    const uint32_t status = m.bus.sbFifoStatus();
    const bool clear = (status & bit) == 0;
    g.r(2) = 0xa05f688cu;
    g.r(3) = clear;
    g.wr32(g.r(4), clear);
    g.s.set_t(clear);
    g.r(0) = 0;
    g.ret();
    return 1;
}
unsigned fifoClear0(HybridMachine& m) { return fifoClear(m, 1); }
unsigned fifoClear4(HybridMachine& m) { return fifoClear(m, 16); }

// 8c12fce8: resume the channel whose index is at *r4 (suspend flag 0); returns 0.
unsigned channelResume(HybridMachine& m) {
    Guest g(m);
    uint32_t block = 0;
    const unsigned ch = channelOf(g, g.rd32(g.r(4)), block);
    g.r(2) = kG2State;
    g.r(3) = g.rd32(g.rd32(kG2State));
    g.r(1) = 0;
    g.r(4) = block;
    m.bus.g2DmaSuspend(ch, 0);
    g.r(0) = 0;
    g.ret();
    return 1;
}

// 8c12fda0: suspend the channel whose index is at *r4 (flag 1) inside a critical section; returns 0.
unsigned channelSuspend(HybridMachine& m) {
    Guest g(m);
    const uint32_t level = g.imask();
    uint32_t block = 0;
    const unsigned ch = channelOf(g, g.rd32(g.r(4)), block);
    g.r(5) = level;
    g.r(3) = g.rd32(g.rd32(kG2State));
    m.bus.g2DmaSuspend(ch, 1);
    g.r(2) = 1;
    g.r(4) = block;
    // Back to the caller's mask: r3 = SR without the mask, r1 = 0xffffff0f.
    g.r(3) = g.s.sr & 0xffffff0fu;
    g.r(1) = 0xffffff0fu;
    g.r(0) = 0;
    g.ret();
    return 1;
}

// Calls a native callee as the compiled code would (PR = the return address) and charges the
// callee's last block at the return.
void call(HybridMachine& m, unsigned (*callee)(HybridMachine&), uint32_t back) {
    callee(m);
    m.boundary(back);
}

// 8c104c9c / 8c104bf4: suspend or resume the four channels (structures of 52 bytes after the
// state pointer), then [8c206bc8] = 1 or 0. Saves r14-r11 and PR on the stack.
unsigned allChannels(HybridMachine& m, bool suspend) {
    Guest g(m);
    g.push(g.r(14));
    g.push(g.r(13));
    g.push(g.r(12));
    g.push(g.r(11));
    g.r(14) = 0;
    g.push(g.s.pr);
    const uint32_t loop = suspend ? 0x8c104caeu : 0x8c104c06u, back = suspend ? 0x8c104cb6u : 0x8c104c0eu;
    const uint32_t after = suspend ? 0x8c104cbcu : 0x8c104c14u;
    // resumeAll (8c104bf4) starts 12 bytes before a 256-byte page of the compiled image: its
    // first block ends at the page.
    if (!suspend) m.boundary(0x8c104c00u);
    g.r(13) = 0xd0;
    g.r(12) = kG2State;
    g.r(11) = suspend ? 0x8c12fda0u : 0x8c12fce8u;
    for (;;) {
        g.r(4) = g.rd32(kG2State) + 4 + g.r(14);
        g.s.pr = back;
        m.boundary(g.r(11));                        // the block up to the call
        call(m, suspend ? &channelSuspend : &channelResume, back);
        g.r(14) += 52;
        const bool done = g.r(14) >= g.r(13);
        g.s.set_t(done);
        m.boundary(done ? after : loop);            // the loop test
        if (done) break;
    }
    g.r(3) = 0x8c206bc8u;
    g.r(2) = suspend ? 1 : 0;
    g.wr32(0x8c206bc8u, g.r(2));
    g.r(0) = 0;
    g.s.pr = g.pop();
    g.r(11) = g.pop();
    g.r(12) = g.pop();
    g.r(13) = g.pop();
    g.r(14) = g.pop();
    g.ret();
    return 1;                                       // the return block
}
unsigned suspendAll(HybridMachine& m) { return allChannels(m, true); }
unsigned resumeAll(HybridMachine& m) { return allChannels(m, false); }

// 8c104a34 / 8c104ce0: wait until the FIFO bit is clear, counting each pass at the state
// offset (0x110 or 0x10c). Saves r14, r13 and PR, keeps the flag in a stack word. Runs with
// interrupts enabled: every block boundary can take an interrupt.
unsigned waitFifo(HybridMachine& m, uint32_t bit, uint32_t counter, uint32_t entry) {
    Guest g(m);
    const uint32_t poll = bit == 1 ? 0x8c12fbbcu : 0x8c12fec4u;
    const uint32_t loop = entry + 0x0c, back = entry + 0x10, second = entry + 0x16, done = entry + 0x26;
    g.push(g.r(14));
    g.push(g.r(13));
    g.push(g.s.pr);
    g.r(15) -= 4;
    g.r(14) = poll;
    g.r(13) = kG2State;
    for (;;) {
        g.r(4) = g.r(15);
        g.s.pr = back;
        m.boundary(poll);                            // the block up to the call
        fifoClear(m, bit);
        m.boundary(back);                            // the callee's block
        g.r(0) = g.rd32(g.r(15));
        g.s.set_t(g.r(0) == 1);
        m.boundary(g.r(0) == 1 ? second : loop);     // first test
        if (g.r(0) != 1) continue;
        g.r(0) = counter;
        g.r(2) = g.rd32(kG2State);
        g.r(3) = g.rd32(g.r(2) + counter) + 1;
        g.wr32(g.r(2) + counter, g.r(3));
        // 8c104ce0: the second test crosses the 256-byte page at 8c104d00 (one more block).
        if (entry == 0x8c104ce0u) m.boundary(0x8c104d00u);
        g.r(0) = g.rd32(g.r(15));
        g.s.set_t(g.r(0) == 1);
        m.boundary(g.r(0) == 1 ? done : loop);       // second test
        if (g.r(0) == 1) break;
    }
    g.r(0) = 0;
    g.r(15) += 4;
    g.s.pr = g.pop();
    g.r(13) = g.pop();
    g.r(14) = g.pop();
    g.ret();
    return 1;                                        // the return block
}
unsigned waitFifo0(HybridMachine& m) { return waitFifo(m, 1, 0x110, 0x8c104a34u); }
unsigned waitFifo4(HybridMachine& m) { return waitFifo(m, 16, 0x10c, 0x8c104ce0u); }

// 8c0dfbec: *r5 = 1 when the channel at *r4 is transferring (bit 0 of its start register);
// returns 0. Critical section; crosses the page at 8c0dfc00.
unsigned channelBusy(HybridMachine& m) {
    Guest g(m);
    const uint32_t level = g.enterCritical();
    g.r(3) = 0xffffff0fu;
    g.r(6) = level;
    m.boundary(0x8c0dfc00u);
    uint32_t block = 0;
    const unsigned ch = channelOf(g, g.rd32(g.r(4)), block);
    g.r(3) = kG2State;
    g.r(2) = g.rd32(g.rd32(kG2State));
    g.r(1) = g.r(2);
    g.r(4) = block;
    g.r(0) = m.bus.g2DmaStatus(ch);
    const bool idle = (g.r(0) & 1) == 0;
    g.s.set_t(idle);
    if (idle) {
        m.boundary(0x8c0dfc1cu);
        g.r(1) = 0;
    } else {
        g.r(1) = 1;
        m.boundary(0x8c0dfc18u);
        m.boundary(0x8c0dfc1eu);
    }
    g.r(3) = 0xffffff0fu;
    g.wr32(g.r(5), g.r(1));
    g.leaveCritical(level);
    g.r(2) = g.s.sr & 0xffffff0fu;
    g.r(0) = 0;
    g.ret();
    return 1;
}

// 8c12fde8: starts the G2 DMA described by the request at r4 (channel, G2 address, system
// address, length, direction, trigger at +20; flag r5 = interrupt on end). Returns 0, or
// 0x00090180 when the channel is busy. Critical section; writes back the source from the cache
// (compiled 8c0defc2) before the transfer.
unsigned dmaStart(HybridMachine& m) {
    Guest g(m);
    g.push(g.r(14));
    g.push(g.r(13));
    g.push(g.r(12));
    g.push(g.s.pr);
    g.r(15) -= 12;
    g.r(12) = 0;
    g.wr32(g.r(15) + 4, g.r(5));
    g.r(3) = 0xffffff0fu;
    g.r(0) = g.imask();
    m.boundary(0x8c12fe00u);                       // page (still outside the critical section)
    g.wr32(g.r(15) + 8, g.r(0));
    g.enterCritical();
    g.r(3) = kG2State;
    g.r(14) = g.r(4);
    uint32_t block = 0;
    channelOf(g, g.rd32(g.r(14)), block);
    g.r(2) = g.rd32(g.r(14)) << 5;
    g.r(13) = block;
    g.r(2) = 0x8c0dfbecu;
    g.r(5) = g.r(15);
    g.s.pr = 0x8c12fe22u;
    m.boundary(0x8c0dfbecu);                       // up to the call
    channelBusy(m);
    m.boundary(0x8c12fe22u);
    g.r(0) = g.rd32(g.r(15));
    g.s.set_t(g.r(0) == 1);
    if (g.r(0) == 1) {
        m.boundary(0x8c12fe28u);
        g.r(12) = 0x00090180u;
        m.boundary(0x8c12fe84u);
    } else {
        m.boundary(0x8c12fe2eu);
        g.r(3) = 0x8c0defc2u;
        g.r(4) = (g.rd32(g.r(14) + 8) & 0x1fffffffu) | 0xa0000000u;
        g.r(2) = 0xa0000000u;
        g.r(1) = 0x7fffffe0u;
        g.r(5) = g.rd32(g.r(14) + 12) & g.r(1);
        m.callGuest(0x8c0defc2u, 0x8c12fe42u);
        const unsigned ch = (block & 0x1fffffffu) >= 0x005f7800 ? ((block & 0x1fffffffu) - 0x005f7800) / 32 : 0;
        const uint32_t g2Address = g.rd32(g.r(14) + 4), systemAddress = g.rd32(g.r(14) + 8);
        const uint32_t length = g.rd32(g.r(14) + 12), direction = g.rd32(g.r(14) + 16);
        g.r(1) = g.rd32(g.r(15) + 4);
        const bool zero = g.r(1) == 0;
        g.s.set_t(zero);
        if (zero) {
            m.boundary(0x8c12fe5cu);
            g.r(3) = 0;
            m.boundary(0x8c12fe62u);
        } else {
            g.r(3) = 2;
            m.boundary(0x8c12fe60u);
        }
        g.r(1) = g.rd32(g.r(14) + 20);
        g.r(3) |= g.r(1);
        g.r(4) = 1;
        m.bus.g2DmaStart(ch, g2Address, systemAddress, length, direction, g.r(3));
        g.wr32(g.r(14) + 44, 1);
        g.r(3) = kG2State;
        g.r(1) = 0xdc;
        g.r(2) = g.rd32(g.r(14)) << 2;
        g.r(0) = g.rd32(kG2State);
        g.r(1) += g.r(0);
        g.r(2) += g.r(1);
        g.r(0) = g.rd32(g.r(2)) + 1;
        g.wr32(g.r(2), g.r(0));
    }
    g.r(0) = g.rd32(g.r(15) + 8);
    g.r(3) = g.s.sr & 0xffffff0fu;
    g.r(2) = 0xffffff0fu;
    g.leaveCritical(g.r(0));
    g.r(0) = g.r(12);
    g.r(15) += 12;
    g.s.pr = g.pop();
    g.r(12) = g.pop();
    g.r(13) = g.pop();
    g.r(14) = g.pop();
    g.ret();
    return 1;
}

// 8c104a70: the end of a G2 DMA (the request at r4): enable off, flags +44 = 0 and +48 = 1, the
// channel's end counter, the interrupt acknowledged (bit 15 + channel) and read back twice, then
// the request's callback (+28) with its argument (+32). Critical section.
unsigned dmaEnd(HybridMachine& m) {
    Guest g(m);
    g.push(g.r(14));
    g.push(g.s.pr);
    g.r(15) -= 8;
    const uint32_t level = g.enterCritical();
    g.wr32(g.r(15) + 4, level);
    g.r(3) = 0xffffff0fu;
    g.r(6) = kG2State;
    g.r(14) = g.r(4);
    uint32_t block = 0;
    const unsigned ch = channelOf(g, g.rd32(g.r(14)), block);
    (void)ch;
    g.r(4) = block;
    m.bus.g2DmaEnable(ch, 0);
    g.r(5) = 0;
    g.wr32(g.r(14) + 44, 0);
    g.r(5) = 1;
    g.wr32(g.r(14) + 48, 1);
    g.r(0) = g.rd32(kG2State);
    g.r(2) = 0xec + g.r(0);
    g.r(3) = (g.rd32(g.r(14)) << 2) + g.r(2);
    g.r(1) = g.rd32(g.r(3)) + 1;
    g.wr32(g.r(3), g.r(1));
    g.r(4) = 0xa05f6900u;
    g.r(3) = g.rd32(g.r(14)) + 15;
    g.r(5) = 1u << (g.r(3) & 31);
    m.bus.irqAcknowledge(g.r(5));
    g.r(2) = m.bus.irqNormalStatus();
    g.wr32(g.r(15), g.r(2));
    g.r(3) = m.bus.irqNormalStatus();
    g.wr32(g.r(15), g.r(3));
    g.r(2) = g.rd32(g.r(14) + 28);
    const bool none = g.r(2) == 0;
    g.s.set_t(none);
    if (!none) {
        m.boundary(0x8c104ad0u);
        g.r(4) = g.rd32(g.r(14) + 32);
        m.callGuest(g.r(2), 0x8c104ad6u);
    } else {
        m.boundary(0x8c104ad6u);
    }
    g.r(0) = g.rd32(g.r(15) + 4);
    g.r(3) = g.s.sr & 0xffffff0fu;
    g.r(2) = 0xffffff0fu;
    g.leaveCritical(g.r(0));
    g.r(0) = ((g.r(0) & 15) << 4) | g.r(3);       // the SR value it loaded
    g.r(15) += 8;
    g.s.pr = g.pop();
    g.r(14) = g.pop();
    g.ret();
    return 1;
}

// 8c104afc: clears the channel structure of the request at r4 (+24 = 3, the rest 0) and turns
// its enable off. Critical section; crosses the page at 8c104b00. Returns 0.
unsigned channelInit(HybridMachine& m) {
    Guest g(m);
    g.r(15) -= 4;
    g.r(0) = g.s.sr;
    m.boundary(0x8c104b00u);
    g.r(3) = 0xffffff0fu;
    const uint32_t level = g.enterCritical();
    g.wr32(g.r(15), level);
    const uint32_t ch = g.rd32(g.r(4));
    const uint32_t state = g.rd32(kG2State);
    const uint32_t entry = state + 4 + ch * 52;
    g.wr32(entry, ch);
    for (uint32_t off : {40u, 44u, 48u, 4u, 8u, 12u, 16u, 20u}) g.wr32(entry + off, 0);
    g.wr32(entry + 24, 3);
    g.wr32(entry + 28, 0);
    g.wr32(entry + 32, 0);
    uint32_t block = 0;
    const unsigned channel = channelOf(g, ch, block);
    m.bus.g2DmaEnable(channel, 0);
    g.s.macl = ch * 52;
    g.r(1) = block;
    g.r(4) = block;
    g.r(5) = kG2State;
    g.r(6) = entry;
    g.r(7) = 0;
    g.r(2) = g.s.sr & 0xffffff0fu;
    g.r(3) = 0xffffff0fu;
    g.leaveCritical(level);
    g.r(0) = 0;
    g.r(15) += 4;
    g.ret();
    return 1;
}

// 8c104c38: the G2 protection register from the two addresses in r4 and r5 (bits 20-26 of each,
// the high one in bits 8-14, key 0x4659); the value is also kept at 8c1588f0. Returns 0.
unsigned protection(HybridMachine& m) {
    Guest g(m);
    const uint32_t level = g.imask();
    const uint32_t high = ((g.r(4) & 0x07f00000u) >> 20) << 8, low = (g.r(5) & 0x07f00000u) >> 20;
    const uint32_t value = high | low | 0x46590000u;
    g.r(6) = level;
    g.r(4) = high;
    g.r(7) = low;
    g.r(5) = value;
    m.bus.g2Protection(value);
    g.r(1) = 0x8c1588f0u;
    g.wr32(0x8c1588f0u, value);
    g.r(2) = 0xffffff0fu;
    g.r(3) = g.s.sr & 0xffffff0fu;
    g.r(0) = 0;
    g.ret();
    return 1;
}
} // namespace

} // namespace ib::sdk
namespace ib::sdk {
void installG2(HybridMachine& m) {
    m.replace(0x8c12fbbc, &fifoClear0);
    m.replace(0x8c12fec4, &fifoClear4);
    m.replace(0x8c12fce8, &channelResume);
    m.replace(0x8c12fda0, &channelSuspend);
    m.replace(0x8c104c9c, &suspendAll);
    m.replace(0x8c104bf4, &resumeAll);
    m.replace(0x8c104a34, &waitFifo0);
    m.replace(0x8c104ce0, &waitFifo4);
    m.replace(0x8c0dfbec, &channelBusy);
    m.replace(0x8c12fde8, &dmaStart);
    m.replace(0x8c104a70, &dmaEnd);
    m.replace(0x8c104afc, &channelInit);
    m.replace(0x8c104c38, &protection);
}

} // namespace ib::sdk
