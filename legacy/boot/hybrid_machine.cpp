// SPDX-License-Identifier: MIT
#include "hybrid_machine.hpp"

#include "ib/port/providers.hpp"
#include "legacy/firmware/disc_boot.hpp"
#include "legacy/pvr/pvr_render.hpp"
#include "sh4/image.hpp"

#include <chrono>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace ib::boot {
namespace {
thread_local BootBus* activeBus = nullptr;

void cacheOperation(hh::sh4::Sh4State&, uint32_t address, uint32_t opcode) {
    if ((opcode & 0xf0ff) == 0x0083 && activeBus) activeBus->prefetch(address);
}

std::vector<uint8_t> readAll(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) throw std::runtime_error("cannot open " + path.string());
    std::vector<uint8_t> data(size_t(in.tellg()));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(data.data()), std::streamsize(data.size())))
        throw std::runtime_error("cannot read " + path.string());
    return data;
}

bool hasDelaySlot(uint16_t op) {
    const uint16_t low = op & 0xf0ff, high = op & 0xf000, cond = op & 0xff00;
    return op == 0x000b || op == 0x002b || low == 0x0003 || low == 0x0023 || low == 0x402b || low == 0x400b ||
           high == 0xa000 || high == 0xb000 || cond == 0x8d00 || cond == 0x8f00;
}
}

HybridMachine::HybridMachine(const Inputs& in) {
    bus.soundCpu = &aica;
    if (in.disc) firmware.setDisc(*in.disc);
    else firmware.mountGdi(in.gdi);
    if (in.entry.empty()) {
        // Console clock in seconds since 1950-01-01, for the RTC and the flash settings.
        const port::HostClock host;
        const uint32_t rtc = (in.clock ? in.clock : static_cast<const port::Clock*>(&host))->secondsSince1950();
        bus.setClock(rtc);
        if (!in.flashImage.empty()) firmware.setFlash(in.flashImage);
        else if (in.flash.empty()) firmware.setFlash(legacy::makeDefaultFlash(rtc, 0x0123456789abcdefull));
        else firmware.loadFlash(in.flash);
        legacy::prepareDiscBoot(bus, firmware, state, aica);
        state.on_cache = cacheOperation;
        activeBus = &bus;
        return;
    }
    firmware.loadFlash(in.flash);
    const auto ram = readAll(in.entry / "start.ram");
    if (ram.size() != bus.ram.size()) throw std::runtime_error("invalid RAM capture size");
    std::copy(ram.begin(), ram.end(), bus.ram.begin());
    const auto pvr = readAll(in.entry / "start.pvr");
    if (pvr.size() < 0x2000) throw std::runtime_error("invalid PVR register capture");
    std::vector<uint32_t> words(0x2000 / 4);
    std::copy_n(pvr.begin(), 0x2000, reinterpret_cast<uint8_t*>(words.data()));
    bus.restorePvrRegisters(words.data(), words.size());

    // 59 GDB fields: R0-R15, PC, PR, GBR, VBR, MACH, MACL, SR, FPUL, FPSCR,
    // FR0-FR15, SSR, SPC, bank 1 R0-R7, bank 0 R0-R7.
    const auto regsBytes = readAll(in.entry / "start.regs");
    std::array<uint32_t, 59> r;
    if (regsBytes.size() != sizeof(r)) throw std::runtime_error("invalid register capture size");
    std::copy(regsBytes.begin(), regsBytes.end(), reinterpret_cast<uint8_t*>(r.data()));
    if (r[16] != 0xac010000 || !std::equal(r.begin(), r.begin() + 8, r.begin() + 43))
        throw std::runtime_error("expected a USA entry capture with bank 1 active");
    state.reset(r[16]);
    state.set_sr(r[22]);
    state.set_fpscr(r[24]);
    std::copy_n(r.begin(), 16, state.r);
    std::copy_n(r.begin() + 25, 16, state.fr);
    std::copy_n(r.begin() + 51, 8, state.rbank);
    state.pr = r[17]; state.gbr = r[18]; state.vbr = r[19];
    state.mach = r[20]; state.macl = r[21]; state.fpul = r[23]; state.ssr = r[41]; state.spc = r[42];
    state.on_cache = cacheOperation;
    activeBus = &bus;
}

HybridMachine::~HybridMachine() {
    if (activeBus == &bus) activeBus = nullptr;
}

void HybridMachine::step() {
    recent_[blocks % recent_.size()] = state.pc;
    ++blocks;
    const auto base = (state.pc & 0xe0000000u) | 0x0c010000u;
    if (!image::runBlock(state, bus, base) && !firmware.dispatch(state, bus)) {
        auto s = state.step(bus);
        interpretedPcs.insert(s.addr);
        ++interpreted;
        if (!s.illegal && hasDelaySlot(s.opcode)) {
            // Interrupts are not accepted between a branch and its delay slot.
            s = state.step(bus);
            interpretedPcs.insert(s.addr);
            ++interpreted;
        }
        if (s.illegal) throw std::runtime_error("illegal instruction outside the compiled image");
    }
    bus.tick(state, kBlockCycles);
    firmware.advance(bus, kBlockCycles);
}

std::string HybridMachine::describe(const std::exception& error) const {
    std::ostringstream out;
    out << error.what() << " at PC=" << std::hex << state.pc << " PR=" << state.pr << " SR=" << state.sr << std::dec
        << " after " << blocks << " blocks\nrecent:";
    for (size_t i = 0; i < recent_.size(); ++i) out << ' ' << std::hex << recent_[(blocks + i) % recent_.size()];
    return out.str();
}

void HybridMachine::attachFrames(port::FrameSink& sink) {
    bus.onDisplay = [this, &sink, pixels = std::vector<uint32_t>()](bool odd, const pvr::RegisterRead& regs) mutable {
        int w = 0, h = 0;
        const bool visible = pvr::readFramebuffer(regs, bus.vram, odd, pixels, w, h);
        port::FrameView view;
        view.field = bus.displayField;
        if (visible) { view.width = w; view.height = h; view.rgba = pixels; }
        // Internal resolution: the field shows the frame just rendered in high resolution.
        if (visible) {
            if (const auto* high = bus.highFrameAt(regs(0x005f8050))) { // FB_R_SOF1
                view.width = int(high->width);
                view.height = int(high->height);
                view.rgba = high->rgba;
                view.content = high->serial;
            }
        }
        sink.present(view);
    };
}

} // namespace ib::boot
