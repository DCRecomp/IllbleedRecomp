// SPDX-License-Identifier: MIT
// IB15 debug tool: the arguments and the first destination word of each call of the G2 read
// (8c0dfc3c), compiled or native, for the first N calls.
#include "compiled_inputs.hpp"
#include "ib/port/providers.hpp"
#include "legacy/disc/gdi_disc.hpp"
#include <cstdio>
#include <cstdlib>
int main(int argc, char** argv) {
    if (argc != 5) return 2;
    ib::legacy::GdiDisc disc(argv[1]);
    ib::boot::HybridMachine::Inputs in;
    in.disc = &disc;
    in.flash = argv[2];
    static const ib::port::FixedClock clock(1'600'000'000);
    in.clock = &clock;
    in = withCompiledCode(in);
    ib::boot::HybridMachine m(in);
    const unsigned limit = unsigned(std::atoi(argv[4]));
    struct Open { uint32_t ret, sp, dst, unit, count, src, s1, s2; uint64_t blocks; };
    std::vector<Open> open;
    unsigned calls = 0;
    m.onBlock = [&](uint32_t pc) {
        while (!open.empty() && pc == open.back().ret && m.state.r[15] == open.back().sp) {
            const auto& o = open.back();
            if (calls <= limit)
                std::printf("call src=%08x dst=%08x unit=%u count=%u strides=%u/%u -> %08x r0=%08x blocks=%llu\n", o.src, o.dst, o.unit,
                            o.count, o.s1, o.s2, m.bus.read32(o.dst & ~3u), m.state.r[0], (unsigned long long)(m.blocks - o.blocks));
            open.pop_back();
        }
        if (!open.empty() && calls == 1) std::printf("  block %08x\n", pc);
        if ((pc & 0x1fffffff) == 0x0c0dfc3c) {
            ++calls;
            const uint32_t sp = m.state.r[15];
            open.push_back({m.state.pr, sp, m.state.r[5], m.state.r[6], m.state.r[7], m.state.r[4], m.bus.read32(sp), m.bus.read32(sp + 4), m.blocks});
        }
    };
    const uint64_t fields = std::strtoull(argv[3], nullptr, 10);
    while (m.bus.fields < fields) m.step();
    return 0;
}
