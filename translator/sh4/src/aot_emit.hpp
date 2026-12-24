// SPDX-License-Identifier: MIT
#pragma once
#include <map>
#include <cstdint>
#include <iosfwd>
#include <string>

namespace ib::codegen {
std::string hex(std::uint32_t value);
// IB15: image offset -> native service id for the device accesses compiled as service calls.
void setNativeSites(const std::map<std::uint32_t, std::uint32_t>& sites);
// In mapped images, PC-relative constants retain the active SH-4 address alias.
void emitRegisterOperation(std::ostream&, std::uint16_t, std::uint32_t pc, bool delaySlot, bool mapped = false);
}
