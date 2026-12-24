// SPDX-License-Identifier: MIT
// IB09 validation host: runs the hybrid boot twice from the game entry with
// the same route and checks that the device events (interrupt bits raised by
// DMA, Maple, render, vertical blank and TA list ends) happen at the same
// emulated cycles in the same order, and that the machines end identical.
#include "ib/port/providers.hpp"
#include "system/machine/hybrid_machine.hpp"

#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {
struct Run {
    std::vector<ib::boot::BootBus::TraceEntry> trace;
    uint64_t ramHash = 0, vramHash = 0, fields = 0;
};

uint64_t fnv(const std::vector<uint8_t>& data) {
    uint64_t h = 1469598103934665603ull;
    for (auto b : data) { h ^= b; h *= 1099511628211ull; }
    return h;
}

Run run(const fs::path& entry, const fs::path& gdi, const fs::path& flash, uint64_t fields) {
    Run r;
    ib::boot::HybridMachine m({entry, gdi, flash});
    uint32_t polls = 0;
    // Start pulses every 150 polls, as in the IB06 route.
    ib::port::FunctionPad pad([&] {
        ++polls;
        ib::port::PadState s;
        if (polls >= 120 && (polls - 120) % 150 < 4) s.buttons = ib::port::PadStart;
        return s;
    });
    m.bus.pad = &pad;
    m.bus.trace = &r.trace;
    while (m.bus.fields < fields) m.step();
    r.ramHash = fnv(m.bus.ram);
    r.vramHash = fnv(m.bus.vram);
    r.fields = m.bus.fields;
    return r;
}
}

int main(int argc, char** argv) {
    if (argc != 5) {
        std::cerr << "usage: ib_us_event_order ENTRY_CAPTURE GDI FLASH FIELDS\n";
        return 2;
    }
    try {
        const uint64_t fields = std::stoull(argv[4]);
        const Run a = run(argv[1], argv[2], argv[3], fields);
        const Run b = run(argv[1], argv[2], argv[3], fields);
        bool ordered = true;
        for (size_t i = 1; i < a.trace.size(); ++i) ordered &= a.trace[i - 1].cycle <= a.trace[i].cycle;
        uint32_t kinds = 0;
        for (const auto& e : a.trace) kinds |= e.bits;
        size_t first = 0;
        while (first < std::min(a.trace.size(), b.trace.size()) && a.trace[first] == b.trace[first]) ++first;
        std::cout << "events=" << a.trace.size() << " interrupt_bits_seen=0x" << std::hex << kinds << std::dec
                  << " ordered=" << ordered << " identical_prefix=" << first << "/" << b.trace.size()
                  << " ram_equal=" << (a.ramHash == b.ramHash) << " vram_equal=" << (a.vramHash == b.vramHash) << '\n';
        const bool ok = ordered && a.trace == b.trace && a.ramHash == b.ramHash && a.vramHash == b.vramHash && !a.trace.empty();
        return ok ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
