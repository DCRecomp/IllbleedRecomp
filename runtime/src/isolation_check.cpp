// SPDX-License-Identifier: MIT
// Compiled with only runtime/include on the include path: the port boundary
// must not depend on SH-4 state, guest memory or the legacy hardware model.
#include "ib/port/port.hpp"
#include "ib/port/file_disc.hpp"
#include "ib/port/providers.hpp"

#if __has_include("sh4/cpu.hpp") || __has_include("legacy/boot/boot_bus.hpp")
#error "the port include path must not reach SH-4 or legacy headers"
#endif

namespace ib::port {
static_assert(sizeof(PadState) <= 8, "PadState stays a plain value");
}
