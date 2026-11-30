// SPDX-License-Identifier: MIT
// IB04: contract between C++ emitted by ib-sh4-aot and the program that links it.
//
// A translated function has the signature `void name(Sh4State&, Sh4Bus&)` and
// returns when the guest executes rts (s.pc = return address) or after a tail
// jump. Calls and register jumps leave the translated input through dispatch().
#pragma once

#include <cstdint>

#include "sh4/bus.hpp"
#include "sh4/cpu.hpp"

namespace hh::sh4::aot {

// Runs the translated code for guest address `target`, already stored in s.pc. The host owns the
// address -> function table and decides what happens for unknown targets.
void dispatch(Sh4State& s, Sh4Bus& bus, std::uint32_t target);

// Called when a call comes back with s.pc different from the return address
// stored in PR (longjmp, PR rewritten by the callee). The translated caller
// returns right after this hook.
void return_mismatch(Sh4State& s, Sh4Bus& bus, std::uint32_t expected);

} // namespace hh::sh4::aot
