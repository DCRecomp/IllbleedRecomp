// SPDX-License-Identifier: MIT
// Validation build only (IB15): the reference ARM7 interpreter, used for
// synthetic programs, for code outside the compiled sound driver and as the
// reference the compiled driver is compared with.
#include "system/aica/arm7.hpp"

namespace ib::aica {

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
