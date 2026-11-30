// SPDX-License-Identifier: MIT
#include "sh4/aot_runtime.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>

using hh::sh4::Sh4Bus;
using hh::sh4::Sh4State;
void us_entry(Sh4State&, Sh4Bus&);

namespace {
constexpr uint32_t entry = 0xac010000;
constexpr uint32_t nextPc = 0x8c0d0b80;
constexpr uint32_t ccr = 0xff00001c;
unsigned transfers = 0;

// Only the accesses observed in the entry block are supported.
class EntryBus final : public Sh4Bus {
public:
    explicit EntryBus(const char* path) {
        std::ifstream image(path, std::ios::binary);
        if (!image) throw std::runtime_error("cannot open boot image");
        bytes.assign(std::istreambuf_iterator<char>{image}, {});
    }
    uint8_t read8(uint32_t a) override { return static_cast<uint8_t>(readImage(a, 1)); }
    uint16_t read16(uint32_t a) override { return static_cast<uint16_t>(readImage(a, 2)); }
    uint32_t read32(uint32_t a) override {
        if (a != ccr) return readImage(a, 4);
        if (ccrReads++ || ccrWrites) throw std::runtime_error("unexpected CCR read");
        return 0; // R1 observed after the load in Flycast.
    }
    void write8(uint32_t, uint8_t) override { throw std::runtime_error("unexpected byte write"); }
    void write16(uint32_t, uint16_t) override { throw std::runtime_error("unexpected word write"); }
    void write32(uint32_t a, uint32_t v) override {
        if (a != ccr || v != 0x800 || ccrReads != 1 || ccrWrites++)
            throw std::runtime_error("unexpected longword write");
    }
    unsigned ccrReads = 0, ccrWrites = 0;

private:
    std::vector<uint8_t> bytes;
    uint32_t readImage(uint32_t a, unsigned width) const {
        const uint32_t offset = a - entry;
        if ((a % width) || offset > bytes.size() || bytes.size() - offset < width)
            throw std::runtime_error("unexpected image read");
        uint32_t result = 0;
        for (unsigned i = 0; i < width; ++i)
            result |= uint32_t{bytes[offset + i]} << (8 * i);
        return result;
    }
};
}

namespace hh::sh4::aot {
void dispatch(Sh4State& s, Sh4Bus&, uint32_t target) {
    if (target != nextPc || s.pc != nextPc) throw std::runtime_error("unexpected transfer");
    ++transfers;
}
void return_mismatch(Sh4State&, Sh4Bus&, uint32_t) { throw std::runtime_error("unexpected return"); }
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        EntryBus bus(argv[1]);
        Sh4State state;
        state.reset(entry);
        // Initial state captured with the IB01 Flycast HLE configuration.
        state.r[15] = 0x8c00f400;
        state.pr = 0xac00e0b2;
        state.gbr = 0x8c000000;
        state.vbr = 0x8c00f400;
        state.macl = 0x28;
        state.set_fpscr(0x40000);
        const auto initial = state;
        us_entry(state, bus);
        std::array<uint32_t, 16> expected{};
        expected[0] = nextPc;
        expected[1] = expected[2] = 0x800;
        expected[15] = initial.r[15];
        if (!std::equal(expected.begin(), expected.end(), state.r) ||
            state.pc != nextPc || state.sr != initial.sr || state.pr != initial.pr ||
            state.gbr != initial.gbr || state.vbr != initial.vbr || state.mach != initial.mach ||
            state.macl != initial.macl || state.fpul != initial.fpul || state.fpscr != initial.fpscr ||
            transfers != 1 || bus.ccrReads != 1 || bus.ccrWrites != 1)
            throw std::runtime_error("native state differs from the Flycast checkpoint");
        std::cout << "Flycast checkpoint matched at 0x" << std::hex << state.pc << '\n';
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
