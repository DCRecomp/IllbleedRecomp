// SPDX-License-Identifier: MIT
// IB06 validation host: boots the USA disc through the firmware model and the
// IP.BIN bootstrap up to the game entry 0xAC010000, then compares memory,
// registers and PVR registers with the Flycast entry capture.
#include "compiled_inputs.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace fs = std::filesystem;

namespace {
std::vector<uint8_t> readAll(const fs::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) throw std::runtime_error("cannot open " + path.string());
    std::vector<uint8_t> data(size_t(in.tellg()));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(data.data()), std::streamsize(data.size()));
    return data;
}
}

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "usage: ib_us_disc_entry ENTRY_CAPTURE GDI FLASH\n";
        return 2;
    }
    const fs::path capture = argv[1];
    try {
        ib::boot::HybridMachine m(withCompiledCode({{}, argv[2], argv[3]}));
        while (m.state.pc != 0xac010000) {
            if (m.blocks > 50'000'000) throw std::runtime_error("bootstrap did not reach the game entry");
            try { m.step(); } catch (const std::exception& e) { throw std::runtime_error(m.describe(e)); }
        }
        int failures = 0;
        // Memory.
        const auto ram = readAll(capture / "start.ram");
        size_t ramDiff = 0;
        // 0x8c000078-0x8c00007b hold the clock stamped at power-on: excluded.
        for (size_t i = 0; i < ram.size(); ++i) {
            if (ram[i] == m.bus.ram[i] || (i >= 0x78 && i < 0x7c)) continue;
            if (ramDiff < 16)
                std::cout << "ram 0x" << std::hex << (0x8c000000 + i) << " native=" << int(m.bus.ram[i])
                          << " reference=" << int(ram[i]) << std::dec << '\n';
            ++ramDiff;
        }
        std::cout << "ram differing bytes=" << ramDiff << '\n';
        failures += ramDiff != 0;
        // Registers (GDB order).
        const auto regBytes = readAll(capture / "start.regs");
        const auto* r = reinterpret_cast<const uint32_t*>(regBytes.data());
        const auto& s = m.state;
        const bool bank1 = (s.sr & hh::sh4::kSrMD) && (s.sr & hh::sh4::kSrRB);
        uint32_t mine[59] = {};
        std::copy_n(s.r, 16, mine);
        const uint32_t special[] = {s.pc, s.pr, s.gbr, s.vbr, s.mach, s.macl, s.sr, s.fpul, s.fpscr};
        std::copy(std::begin(special), std::end(special), mine + 16);
        std::copy_n(s.fr, 16, mine + 25);
        mine[41] = s.ssr; mine[42] = s.spc;
        std::copy_n(bank1 ? s.r : s.rbank, 8, mine + 43);
        std::copy_n(bank1 ? s.rbank : s.r, 8, mine + 51);
        int regDiff = 0;
        for (int i = 0; i < 59; ++i)
            if (mine[i] != r[i]) {
                std::cout << "register field " << i << " native=0x" << std::hex << mine[i] << " reference=0x" << r[i]
                          << std::dec << '\n';
                ++regDiff;
            }
        std::cout << "register fields differing=" << regDiff << '\n';
        failures += regDiff != 0;
        // PVR registers 0x005f8000-0x005f9fff, excluding the live SPG status.
        const auto pvr = readAll(capture / "start.pvr");
        int pvrDiff = 0;
        for (uint32_t o = 0; o < 0x2000; o += 4) {
            if (o == 0x10c) continue;
            const uint32_t ref = pvr[o] | pvr[o+1] << 8 | pvr[o+2] << 16 | uint32_t(pvr[o+3]) << 24;
            const uint32_t nat = m.bus.reg(0x005f8000 + o);
            if (ref != nat && o >= 8) {
                std::cout << "pvr 0x" << std::hex << (0x005f8000 + o) << " native=0x" << nat << " reference=0x" << ref
                          << std::dec << '\n';
                ++pvrDiff;
            }
        }
        std::cout << "pvr registers differing=" << pvrDiff << "\ninterpreted_instructions=" << m.interpreted << '\n';
        failures += pvrDiff != 0;
        // IB15: the compiled bootstrap reaches the entry without the interpreter.
        if (compiledRequested()) {
            std::cout << "compiled bootstrap blocks=" << m.bootstrapBlocks << '\n';
            failures += m.interpreted != 0 || m.bootstrapBlocks == 0;
        }
        return failures ? 1 : 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
