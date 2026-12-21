// SPDX-License-Identifier: MIT
#include "sh4/image.hpp"
#include <iostream>
#include <stdexcept>
using namespace hh::sh4;

namespace {
struct Bus final : Sh4Bus {
    uint32_t callee{};
    uint32_t read32(uint32_t a) override {
        if (a == 0x2000) return callee;
        if (a == 0x3000 || a == 0x3004) return 1;
        throw std::runtime_error("unexpected long read");
    }
    uint16_t read16(uint32_t a) override {
        if (a == 0x3008 || a == 0x300a) return 2;
        throw std::runtime_error("unexpected word read");
    }
    uint8_t read8(uint32_t) override { throw std::runtime_error("unexpected byte read"); }
    void write8(uint32_t,uint8_t) override { throw std::runtime_error("unexpected byte write"); }
    void write16(uint32_t,uint16_t) override { throw std::runtime_error("unexpected word write"); }
    void write32(uint32_t,uint32_t) override { throw std::runtime_error("unexpected long write"); }
};
void require(bool ok) { if (!ok) throw std::runtime_error("unexpected image state"); }
void check(uint32_t base) {
    Bus bus;
    Sh4State s;
    s.reset(base);
    bus.callee = base + 8191 * 2;
    s.r[2] = 0x2000;
    auto block = [&] { require(ib::image::runBlock(s, bus, base)); };
    auto faults = [&](unsigned offset) {
        s.pc = base + offset;
        try { block(); } catch (const std::runtime_error&) { return s.pc == base + offset; }
        return false;
    };
    block(); require(s.pc == bus.callee && s.pr == base+6 && s.r[0] == 1);
    block(); require(s.pc == base+8193*2 && s.r[0] == 3);
    block(); require(s.pc == base+6 && s.r[0] == 11);
    block(); require(s.pc == base+14 && !s.t());
#ifdef IB_IMAGE_STOP_CHECKS
    require(ib::image::runBlock(s, bus, base, base+16) && s.pc == base+16 && s.r[0] == 15);
#else
    bool refused = false; // a stop that would be ignored is an error, before any change
    try { ib::image::runBlock(s, bus, base, base+16); } catch (const std::logic_error&) { refused = true; }
    require(refused && s.pc == base+14 && s.r[0] == 11);
#endif
    require(faults(16));
    s.on_trapa = [](Sh4State& cpu, uint32_t imm) { require(imm == 10); cpu.pc = cpu.pr; };
    block(); require(s.pc == base+6);
    require(faults(20) && faults(32) && faults(8196*2));
    s.pc = base+1;
    require(!ib::image::runBlock(s,bus,base));
    s.pc = base+8197*2;
    require(!ib::image::runBlock(s,bus,base));
    s.pc = base+24;
    s.r[1] = 0x3000;
    s.mach = 0xabcd7fff;
    s.macl = UINT32_MAX;
    s.set_sr_bit(kSrS,true);
#ifdef IB_IMAGE_STOP_CHECKS
    require(ib::image::runBlock(s,bus,base,base+26));
    require(s.r[1] == 0x3008 && s.mach == 0xabcd7fff && s.macl == UINT32_MAX);
#else
    s.pc = base+26; // the first MAC, whose saturation is checked above, is skipped
    s.r[1] = 0x3008;
#endif
    s.macl = INT32_MAX;
    s.mach = 2;
    block();
    require(s.r[1] == 0x300c && s.macl == INT32_MAX && s.mach == 3 && s.pc == s.pr);
}
}
int main() {
    try { check(0x8c010000); check(0xac010000); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
