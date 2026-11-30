// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

#include "sh4/aot_runtime.hpp"

namespace hh::sh4::aot {

inline constexpr std::uint32_t standaloneScratchBytes = 64u * 1024u;

constexpr bool standaloneImageFits(std::uint32_t base, std::size_t words) {
    constexpr auto maxImageEnd = std::numeric_limits<std::uint32_t>::max() - standaloneScratchBytes;
    return base <= maxImageEnd && words <= (maxImageEnd - base) / sizeof(std::uint16_t);
}

// Runs with the input mapped at base, followed by writable RAM and a stack.
// Returns R0 and reports errors by exception, without writing to the console.
std::uint32_t executeStandalone(void (*program)(Sh4State&, Sh4Bus&),
                                std::span<const std::uint16_t> image,
                                std::uint32_t base, std::uint32_t entry);

// Console entry point for generated standalone programs.
int runStandalone(void (*program)(Sh4State&, Sh4Bus&), std::span<const std::uint16_t> image,
                  std::uint32_t base, std::uint32_t entry);

} // namespace hh::sh4::aot
