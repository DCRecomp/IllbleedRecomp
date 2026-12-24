// SPDX-License-Identifier: MIT
// Product (IB15): the sound CPU runs only the compiled driver. Any other
// instruction is an explicit error, never interpreted.
#include "arm7.hpp"

#include <cstdio>
#include <stdexcept>

namespace ib::aica {

unsigned Arm7::fallback(uint32_t addr) {
    char text[160];
    std::snprintf(text, sizeof text,
                  compiled_ ? "sound CPU left the compiled driver at 0x%08x (word 0x%08x)"
                            : "sound CPU started without the compiled driver (address 0x%08x, word 0x%08x)",
                  addr, bus_.read32(addr));
    throw std::runtime_error(text);
}

} // namespace ib::aica
