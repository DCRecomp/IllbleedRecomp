// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <iosfwd>
#include <string>

namespace ib::codegen {
std::string hex(std::uint32_t value);
// In mapped images, PC-relative constants retain the active SH-4 address alias.
void emitRegisterOperation(std::ostream&, std::uint16_t, std::uint32_t pc, bool delaySlot, bool mapped = false);
}
