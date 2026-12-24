// SPDX-License-Identifier: MIT
// IB15 validation tool: for each call of a compiled function (IB15_FN, hex), the number of
// compiled blocks until it returns (PC = the return address with the entry stack pointer),
// with the native SDK installed except that function. Prints a histogram.
#include "compiled_inputs.hpp"
#include "ib/port/providers.hpp"
#include "legacy/disc/gdi_disc.hpp"

#include <cstdio>
#include <cstdlib>
#include <map>

int main(int argc, char** argv) {
    if (argc != 5) { std::fprintf(stderr, "usage: ib15_fncount GDI FLASH FIELDS FUNCTION\n"); return 2; }
    const uint32_t fn = uint32_t(std::strtoul(argv[4], nullptr, 16));
    ib::legacy::GdiDisc disc(argv[1]);
    ib::boot::HybridMachine::Inputs in;
    in.disc = &disc;
    in.flash = argv[2];
    static const ib::port::FixedClock clock(1'600'000'000);
    in.clock = &clock;
    in = withCompiledCode(in);
    ib::boot::HybridMachine m(in);
    m.replace(fn, nullptr);
    struct Open { uint32_t ret, sp; uint64_t start; };
    std::vector<Open> open;
    std::map<uint64_t, uint64_t> histogram;
    m.onBlock = [&](uint32_t pc) {
        while (!open.empty() && pc == open.back().ret && m.state.r[15] == open.back().sp) {
            ++histogram[m.blocks - open.back().start];
            open.pop_back();
        }
        if ((pc & 0x1fffffff) == (fn & 0x1fffffff)) open.push_back({m.state.pr, m.state.r[15], m.blocks});
    };
    const uint64_t fields = std::strtoull(argv[3], nullptr, 10);
    while (m.bus.fields < fields) m.step();
    for (auto& [blocks, calls] : histogram) std::printf("blocks=%llu calls=%llu\n", (unsigned long long)blocks, (unsigned long long)calls);
    return 0;
}
