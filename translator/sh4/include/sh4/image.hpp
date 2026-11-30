// SPDX-License-Identifier: MIT
#pragma once
#include "sh4/cpu.hpp"
namespace ib::image {
// Implemented by the generated C++. Executes through the next branch or page
// boundary. The host selects the mapped base and handles external transfers.
bool runBlock(hh::sh4::Sh4State&, hh::sh4::Sh4Bus&, std::uint32_t mappedBase,
              std::uint32_t stopBefore = UINT32_MAX);
}
