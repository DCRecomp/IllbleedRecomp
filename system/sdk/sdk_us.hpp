// SPDX-License-Identifier: MIT
#pragma once
// IB15: the functions of the game's SDK that talk to the console hardware, replaced by
// native C++ for the USA edition (addresses of the boot file, checked by its SHA-256 in
// the Builder). Each replacement does what the compiled function did to memory and
// registers, but asks the native services instead of reading or writing a device
// register, and returns the number of compiled blocks the original ran (the logical clock
// moves the same). The equivalence is checked against the IB15.5 references.
#include "system/machine/hybrid_machine.hpp"

namespace ib::sdk {

void installUs(boot::HybridMachine& machine);

// Groups (one per service), installed by installUs.
void installTimer(boot::HybridMachine& machine);
void installG2(boot::HybridMachine& machine);
void installG2Copy(boot::HybridMachine& machine);
void installMaple(boot::HybridMachine& machine);

} // namespace ib::sdk
