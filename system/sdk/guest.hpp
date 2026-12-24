// SPDX-License-Identifier: MIT
#pragma once
// Helpers for the native replacements of SDK functions (IB15): the guest's registers and
// main RAM as the compiled code sees them. Stack pushes write the same words the compiled
// code wrote, so the RAM stays identical.
#include "system/machine/hybrid_machine.hpp"

#include <stdexcept>
#include <string>

namespace ib::sdk {

struct Guest {
    boot::HybridMachine& m;
    hh::sh4::Sh4State& s;
    explicit Guest(boot::HybridMachine& machine) : m(machine), s(machine.state) {}
    uint32_t& r(unsigned n) { return s.r[n]; }
    uint32_t rd32(uint32_t a) { return m.bus.read32(a); }
    uint16_t rd16(uint32_t a) { return m.bus.read16(a); }
    uint8_t rd8(uint32_t a) { return m.bus.read8(a); }
    void wr32(uint32_t a, uint32_t v) { m.bus.write32(a, v); }
    void wr16(uint32_t a, uint16_t v) { m.bus.write16(a, v); }
    void wr8(uint32_t a, uint8_t v) { m.bus.write8(a, v); }
    void push(uint32_t v) { s.r[15] -= 4; wr32(s.r[15], v); }
    uint32_t pop() { const uint32_t v = rd32(s.r[15]); s.r[15] += 4; return v; }
    // The interrupt mask level, raised to 15 and put back as the SDK's critical sections do.
    uint32_t imask() const { return (s.sr >> 4) & 15; }
    void ret() { s.pc = s.pr; }
    // The SDK's critical section: SR mask raised to 15, then put back.
    uint32_t enterCritical() {
        const uint32_t level = imask();
        s.set_sr((s.sr & 0xffffff0fu) | 0xf0u);
        return level;
    }
    void leaveCritical(uint32_t level) { s.set_sr((s.sr & 0xffffff0fu) | ((level & 15) << 4)); }
};

[[noreturn]] inline void unexpected(const char* what, uint32_t value) {
    char text[160];
    std::snprintf(text, sizeof text, "native SDK: %s (0x%08x)", what, value);
    throw std::runtime_error(text);
}

} // namespace ib::sdk
