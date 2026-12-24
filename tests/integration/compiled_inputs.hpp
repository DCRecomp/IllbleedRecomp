// SPDX-License-Identifier: MIT
#pragma once
// IB15: IB_COMPILED=1 runs a validation host in the product configuration
// (compiled IP.BIN bootstrap, routines copied to RAM and sound driver), with
// the interpreters linked only to count what still reaches them (must be 0).
#include "system/aica/sound_driver.hpp"
#include "system/machine/hybrid_machine.hpp"
#include "sh4/image.hpp"

#include <cstdlib>

inline bool compiledRequested() { return std::getenv("IB_COMPILED") != nullptr; }

inline ib::boot::HybridMachine::Inputs withCompiledCode(ib::boot::HybridMachine::Inputs in) {
    if (!compiledRequested()) return in;
    in.bootstrap = {&ib::bootimage::runBlock, ib::bootimage::words, ib::bootimage::wordCount};
    in.codeCopies = ib::boot::usCodeCopies();
    in.soundDriver = &ib::sound::runDriver;
    return in;
}
