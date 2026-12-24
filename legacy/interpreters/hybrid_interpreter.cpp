// SPDX-License-Identifier: MIT
// Validation build only (IB15): SH-4 code outside the compiled images runs on
// the IB03 interpreter, one instruction (with its delay slot) per step.
#include "system/machine/hybrid_machine.hpp"
#include "legacy/disc/gdi_disc.hpp"

#include <stdexcept>

namespace ib::boot {
namespace {
bool hasDelaySlot(uint16_t op) {
    const uint16_t low = op & 0xf0ff, high = op & 0xf000, cond = op & 0xff00;
    return op == 0x000b || op == 0x002b || low == 0x0003 || low == 0x0023 || low == 0x402b || low == 0x400b ||
           high == 0xa000 || high == 0xb000 || cond == 0x8d00 || cond == 0x8f00;
}
}

void HybridMachine::interpretFallback() {
    auto s = state.step(bus);
    interpretedPcs.insert(s.addr);
    ++interpreted;
    if (onInterpret) onInterpret(s.addr, s.opcode);
    if (!s.illegal && hasDelaySlot(s.opcode)) {
        // Interrupts are not accepted between a branch and its delay slot.
        s = state.step(bus);
        interpretedPcs.insert(s.addr);
        ++interpreted;
        if (onInterpret) onInterpret(s.addr, s.opcode);
    }
    if (s.illegal) throw std::runtime_error("illegal instruction outside the compiled image");
}

void HybridMachine::openGdi(const std::filesystem::path& gdi) { legacy::mountGdi(firmware, gdi); }

} // namespace ib::boot
