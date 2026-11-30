// SPDX-License-Identifier: MIT
#include "sh4/aot_runtime.hpp"
#include "sh4/image.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

using hh::sh4::Sh4Bus;
using hh::sh4::Sh4State;
void us_entry(Sh4State&, Sh4Bus&);
void us_cached(Sh4State&, Sh4Bus&);
#ifdef IB_HAS_STARTUP
void us_startup(Sh4State&, Sh4Bus&);
#endif
#ifdef IB_HAS_STARTUP_CALL
void us_startup_call(Sh4State&, Sh4Bus&);
#endif
#ifdef IB_HAS_BOOT_ROUTINE
void us_routine(Sh4State&, Sh4Bus&);
#else
static void us_routine(Sh4State&, Sh4Bus&) { throw std::runtime_error("routine disabled in this build"); }
#endif

namespace {
constexpr uint32_t ramSize = 16u << 20;
constexpr uint32_t ccr = 0xff00001c;
constexpr uint32_t entryPc = 0xac010000, cachedPc = 0x8c0d0b80, stopPc = 0x8c0d23aa;
struct Checkpoint {};
unsigned transfers = 0;
enum class Path { boot, routine, chained, startup };
Path path = Path::boot;
bool runStartupCall = false;

#ifdef IB_FULL_IMAGE
constexpr uint32_t timerStopPc = 0x8c0e1b16;
struct Access {
    uint32_t address;
    unsigned width;
    bool write;
    uint32_t value;
};

// Fixed sequence observed in the native boot probe. The Flycast capture
// independently supplies initial and final state, not an MMIO trace.
constexpr Access timerSetup[] = {
    {0xffd80000, 1, true, 0},
    {0xffd80004, 1, false, 1},
    {0xffd80004, 1, true, 0},
    {0xffd80010, 2, true, 2},
    {0xffd80008, 4, true, 0xffffffff},
    {0xffd8000c, 4, true, 0xffffffff},
    {0xffd80004, 1, false, 0},
    {0xffd80004, 1, true, 1},
};

class TimerReplay {
public:
    uint32_t access(uint32_t address, unsigned width, bool write, uint32_t value = 0) {
        if (next_ == std::size(timerSetup))
            throw std::runtime_error("extra timer access");
        const auto& expected = timerSetup[next_];
        if (expected.address != address || expected.width != width ||
            expected.write != write || (write && expected.value != value))
            throw std::runtime_error("timer access mismatch");
        ++next_;
        return expected.value;
    }

    bool complete() const { return next_ == std::size(timerSetup); }

private:
    size_t next_ = 0;
};
#endif

std::vector<uint8_t> load(const char* path, size_t size) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file || file.tellg() != std::streamoff(size)) throw std::runtime_error(path);
    file.seekg(0);
    std::vector<uint8_t> result(size);
    if (!file.read(reinterpret_cast<char*>(result.data()), size)) throw std::runtime_error(path);
    return result;
}

class ReplayBus final : public Sh4Bus {
public:
    std::vector<uint8_t> ram = load("start.ram", ramSize);
    unsigned ccrReads = 0, ccrWrites = 0;
#ifdef IB_FULL_IMAGE
    TimerReplay* timer = nullptr;
#endif
    uint8_t read8(uint32_t a) override { return static_cast<uint8_t>(read(a, 1)); }
    uint16_t read16(uint32_t a) override { return static_cast<uint16_t>(read(a, 2)); }
    uint32_t read32(uint32_t a) override {
        if (a != ccr) return read(a, 4);
        if (++ccrReads != 1 || ccrWrites) throw std::runtime_error("unexpected CCR read");
        return 0;
    }
    void write8(uint32_t a, uint8_t v) override { write(a, 1, v); }
    void write16(uint32_t a, uint16_t v) override { write(a, 2, v); }
    void write32(uint32_t a, uint32_t v) override {
        if (a != ccr) { write(a, 4, v); return; }
        if (++ccrWrites != 1 || ccrReads != 1 || v != 0x800) throw std::runtime_error("unexpected CCR write");
    }
private:
    static uint32_t offset(uint32_t a, unsigned width) {
        auto base = a & 0xff000000u;
        if ((base != 0x8c000000 && base != 0xac000000) || a % width)
            throw std::runtime_error("invalid RAM access");
        return a & (ramSize - 1);
    }
    uint32_t read(uint32_t a, unsigned width) {
#ifdef IB_FULL_IMAGE
        if (timer && a >= 0xffd80000 && a <= 0xffd80010)
            return timer->access(a, width, false);
#endif
        auto i = offset(a, width);
        uint32_t v = 0;
        for (unsigned j = 0; j < width; ++j) v |= uint32_t{ram[i+j]} << (8*j);
        return v;
    }
    void write(uint32_t a, unsigned width, uint32_t value) {
#ifdef IB_FULL_IMAGE
        if (timer && a >= 0xffd80000 && a <= 0xffd80010) {
            timer->access(a, width, true, value);
            return;
        }
#endif
        auto i = offset(a, width);
        for (unsigned j = 0; j < width; ++j) ram[i+j] = uint8_t(value >> (8*j));
    }
};

using Registers = std::array<uint32_t, 59>;
Registers registers(const char* path) {
    Registers regs{};
    auto bytes = load(path, regs.size()*4);
    for (size_t i=0; i<bytes.size(); ++i) regs[i/4] |= uint32_t{bytes[i]} << (8*(i%4));
    return regs;
}
}

#ifndef IB_FULL_IMAGE
namespace hh::sh4::aot {
void dispatch(Sh4State& s, Sh4Bus& bus, uint32_t pc) {
    ++transfers;
    if (s.pc != pc) throw std::runtime_error("dispatch PC mismatch");
    if (path == Path::routine) throw std::runtime_error("unexpected transfer from boot routine");
    if (pc == cachedPc && transfers == 1) { us_cached(s, bus); return; }
    if (pc == stopPc && transfers == 2) {
        if (path == Path::chained || path == Path::startup) us_routine(s, bus);
        if (path == Path::startup) return;
        throw Checkpoint{};
    }
#ifdef IB_HAS_STARTUP
    if (path == Path::startup && transfers == 3 && pc == 0x8c02e10c) { us_startup(s, bus); return; }
    if (path == Path::startup && transfers == 4 && pc == 0x8c067c08 && s.pr == 0x8c02e398) {
#ifdef IB_HAS_STARTUP_CALL
        if (runStartupCall) us_startup_call(s, bus);
#endif
        throw Checkpoint{};
    }
#endif
    throw std::runtime_error("unexpected transfer");
}
void return_mismatch(Sh4State&, Sh4Bus&, uint32_t) { throw std::runtime_error("unexpected return"); }
}

#endif

int main(int argc, char** argv) {
    try {
        const auto mode = argc == 2 ? std::string_view(argv[1]) : std::string_view{};
        bool knownMode = argc == 1;
#ifdef IB_FULL_IMAGE
        const bool runTimerSetup = mode == "timer-setup";
        knownMode = knownMode || runTimerSetup;
#endif
        if (mode == "routine") path = Path::routine;
        else if (mode == "chained") path = Path::chained;
#ifdef IB_HAS_STARTUP
        else if (mode == "startup") path = Path::startup;
#endif
#ifdef IB_HAS_STARTUP_CALL
        else if (mode == "startup-return") {
            path = Path::startup;
            runStartupCall = true;
        }
#endif
        else if (!knownMode) throw std::runtime_error("unknown checkpoint");
        const bool routine = path == Path::routine;
        const auto expectedStop =
#ifdef IB_FULL_IMAGE
            runTimerSetup ? timerStopPc :
#endif
            runStartupCall ? 0x8c02e398u : path == Path::startup ? 0x8c067c08u :
                                  path == Path::boot ? stopPc : 0x8c0d0b9eu;
        auto start = registers("start.regs"), stop = registers("stop.regs");
        if (start[16] != (routine ? stopPc : entryPc) || stop[16] != expectedStop ||
            (routine && start[17] != stop[16])) throw std::runtime_error("wrong capture PC");
        ReplayBus bus;
        Sh4State s;
        s.reset(start[16]);
        s.set_sr(start[22]);
        s.set_fpscr(start[24]);
        std::copy_n(start.begin(), 16, s.r);
        std::copy_n(start.begin()+25, 16, s.fr);
        s.ssr=start[41]; s.spc=start[42];
        std::copy_n(start.begin()+51, 8, s.rbank);
        if (!std::equal(s.r,s.r+8,start.begin()+43))
            throw std::runtime_error("unsupported initial register bank mapping");
        s.pr=start[17]; s.gbr=start[18]; s.vbr=start[19];
        s.mach=start[20]; s.macl=start[21]; s.fpul=start[23];
#ifdef IB_FULL_IMAGE
        TimerReplay timer;
        if (runTimerSetup) bus.timer = &timer;
        for (unsigned blocks = 0; s.pc != expectedStop; ++blocks) {
            if (blocks >= 5000000 || (!ib::image::runBlock(s, bus, 0x8c010000, expectedStop) &&
                                      !ib::image::runBlock(s, bus, entryPc, expectedStop))) {
                throw std::runtime_error("full image did not reach checkpoint");
            }
        }
        if (runTimerSetup && !timer.complete())
            throw std::runtime_error("missing timer access");
#else
        if (routine) {
            us_routine(s, bus);
        } else {
            try {
                us_entry(s, bus);
                throw std::runtime_error("checkpoint not reached");
            } catch (Checkpoint&) {}
        }
#endif
        const unsigned expectedCcr = routine ? 0 : 1;
        const std::array special{s.pc,s.pr,s.gbr,s.vbr,s.mach,s.macl,s.sr,s.fpul,s.fpscr};
        if (!std::equal(special.begin(), special.end(), stop.begin()+16) ||
            !std::equal(s.r, s.r+16, stop.begin()) ||
            !std::equal(s.fr,s.fr+16,stop.begin()+25) || s.ssr!=stop[41] || s.spc!=stop[42] ||
            !std::equal(s.r,s.r+8,stop.begin()+43) || !std::equal(s.rbank,s.rbank+8,stop.begin()+51) ||
            bus.ccrReads != expectedCcr || bus.ccrWrites != expectedCcr)
            throw std::runtime_error("checkpoint register or CCR mismatch");
        if (bus.ram != load("stop.ram", ramSize)) throw std::runtime_error("checkpoint RAM mismatch");
        std::cout << "Matched 59 GDB fields and 16 MiB of RAM at 0x" << std::hex << s.pc << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
