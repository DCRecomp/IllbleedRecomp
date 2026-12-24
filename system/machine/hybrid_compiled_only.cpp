// SPDX-License-Identifier: MIT
// Product (IB15): every SH-4 instruction runs compiled (boot file, IP.BIN
// bootstrap, routines copied to RAM). Anything else is an explicit error.
#include "hybrid_machine.hpp"

#include <cstdio>
#include <stdexcept>

namespace ib::boot {

void HybridMachine::interpretFallback() {
    char text[160];
    std::snprintf(text, sizeof text, "SH-4 code outside the compiled images at 0x%08x (word 0x%04x)", state.pc,
                  unsigned(bus.read16(state.pc)));
    throw std::runtime_error(text);
}

void HybridMachine::openGdi(const std::filesystem::path&) {
    throw std::runtime_error("the game reads its installed files, not raw disc tracks");
}

} // namespace ib::boot
