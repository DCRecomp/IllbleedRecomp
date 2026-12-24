// SPDX-License-Identifier: MIT
#pragma once
#include "system/aica/arm7.hpp"

namespace ib::sound {
// The game's sound driver (AMAZON/MANATEE.DRV), compiled at installation by
// `ib-recomp --arm7` (IB15). Implemented by the generated C++.
bool runDriver(aica::Arm7& cpu, uint32_t addr, unsigned& cycles);
}
