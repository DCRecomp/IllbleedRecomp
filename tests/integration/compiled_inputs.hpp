// SPDX-License-Identifier: MIT
#pragma once
// IB15: IB_COMPILED=1 runs a validation host in the product configuration
// (compiled IP.BIN bootstrap, routines copied to RAM and sound driver), with
// the interpreters linked only to count what still reaches them (must be 0).
#include "system/aica/sound_driver.hpp"
#include "system/machine/hybrid_machine.hpp"
#include "system/sdk/sdk_us.hpp"
#include "sh4/image.hpp"

#include <cstdlib>
#include <string_view>

inline bool compiledRequested() { return std::getenv("IB_COMPILED") != nullptr; }

// IB15_SDK_SKIP=addr,addr,... (or all) keeps those SDK functions compiled: the comparison with
// and without each native function, and the way to find one that is not equivalent.
inline void sdkForTests(ib::boot::HybridMachine& m) {
    const char* skip = std::getenv("IB15_SDK_SKIP");
    if (skip && std::string_view(skip) == "all") return;
    ib::sdk::installUs(m);
    for (const char* p = skip; p && *p;) {
        char* end = nullptr;
        const unsigned long a = std::strtoul(p, &end, 16);
        if (end == p) break;
        m.replace(uint32_t(a), nullptr);
        p = *end ? end + 1 : end;
    }
}

inline ib::boot::HybridMachine::Inputs withCompiledCode(ib::boot::HybridMachine::Inputs in) {
    if (!compiledRequested()) return in;
    in.bootstrap = {&ib::bootimage::runBlock, ib::bootimage::words, ib::bootimage::wordCount};
    in.codeCopies = ib::boot::usCodeCopies();
    in.soundDriver = &ib::sound::runDriver;
    in.strictContract = true; // a device access outside the native services is an error
    in.sdk = &sdkForTests;
    return in;
}
