// SPDX-License-Identifier: MIT
#pragma once
#include "sh4/cpu.hpp"
namespace ib::image {
// Implemented by the generated C++. Executes through the next branch or page
// boundary. The host selects the mapped base and handles external transfers.
// stopBefore needs an image compiled with IB_IMAGE_STOP_CHECKS (tests only: the
// check runs once per instruction); without it the call throws.
bool runBlock(hh::sh4::Sh4State&, hh::sh4::Sh4Bus&, std::uint32_t mappedBase,
              std::uint32_t stopBefore = UINT32_MAX);
// The translated words (IB15): code the game copies to RAM is checked against them.
extern const std::uint32_t wordCount;
extern const std::uint16_t words[];
}
namespace ib::bootimage {
// The IP.BIN bootstrap compiled from the disc (IB15), mapped at 0x0c008000.
bool runBlock(hh::sh4::Sh4State&, hh::sh4::Sh4Bus&, std::uint32_t mappedBase,
              std::uint32_t stopBefore = UINT32_MAX);
extern const std::uint32_t wordCount;
extern const std::uint16_t words[];
}
