// SPDX-License-Identifier: MIT
// IB15 validation tool: the block sequence of each call of a function (IB15 native port or
// compiled with IB15_SDK_SKIP), with its arguments, for the first N calls. Two runs (native and
// compiled) must print the same lines.
#include "compiled_inputs.hpp"
#include "ib/port/providers.hpp"
#include "legacy/disc/gdi_disc.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>
int main(int argc, char** argv) {
    if (argc != 6) { std::fprintf(stderr, "usage: ib15_fntrace GDI FLASH FIELDS FUNCTION CALLS\n"); return 2; }
    ib::legacy::GdiDisc disc(argv[1]);
    ib::boot::HybridMachine::Inputs in;
    in.disc = &disc;
    in.flash = argv[2];
    static const ib::port::FixedClock clock(1'600'000'000);
    in.clock = &clock;
    in = withCompiledCode(in);
    ib::boot::HybridMachine m(in);
    const uint32_t fn = uint32_t(std::strtoul(argv[4], nullptr, 16)) & 0x1fffffff;
    const unsigned limit = unsigned(std::atoi(argv[5]));
    struct Open { uint32_t ret, sp; std::string line; };
    std::vector<Open> open;
    unsigned calls = 0;
    m.onBlock = [&](uint32_t pc) {
        while (!open.empty() && pc == open.back().ret && m.state.r[15] == open.back().sp) {
            char tail[64];
            std::snprintf(tail, sizeof tail, " | r0=%08x", m.state.r[0]);
            std::printf("%s%s\n", open.back().line.c_str(), tail);
            open.pop_back();
        }
        for (auto& o : open) { char b[16]; std::snprintf(b, sizeof b, " %x", pc & 0xffff); o.line += b; }
        if ((pc & 0x1fffffff) == fn && calls < limit) {
            ++calls;
            char head[160];
            const uint32_t sp = m.state.r[15];
            std::snprintf(head, sizeof head, "call r4=%08x r5=%08x r6=%08x r7=%08x s0=%08x s1=%08x:", m.state.r[4], m.state.r[5],
                          m.state.r[6], m.state.r[7], m.bus.read32(sp), m.bus.read32(sp + 4));
            open.push_back({m.state.pr, sp, head});
        }
    };
    const uint64_t fields = std::strtoull(argv[3], nullptr, 10);
    while (m.bus.fields < fields && (calls < limit || !open.empty())) m.step();
    return 0;
}
