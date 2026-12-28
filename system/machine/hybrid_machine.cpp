// SPDX-License-Identifier: MIT
#include "hybrid_machine.hpp"

#include "ib/port/providers.hpp"
#include "system/firmware/disc_boot.hpp"
#include "system/machine/picture_flow.hpp"
#include "system/pvr/pvr_render.hpp"
#include "sh4/image.hpp"
#include "sh4/ops.hpp"

#include <chrono>

#include <algorithm>
#include <array>
#include <fstream>
#include <span>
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

}

HybridMachine::HybridMachine(const Inputs& in)
    : blockCycles_(in.blockCycles ? in.blockCycles : kBlockCycles), idleCycles_(in.idleCycles),
      bootstrap_(in.bootstrap), copies_(in.codeCopies) {
    bus.soundCpu = &aica;
    if (in.soundDriver) aica.cpu().setCompiled(in.soundDriver);
    if (in.disc) firmware.setDisc(*in.disc);
    else openGdi(in.gdi);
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
        bus.strictContract = in.strictContract; // after the native boot preparation
        if (in.sdk) in.sdk(*this);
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
    bus.strictContract = in.strictContract;
    if (in.sdk) in.sdk(*this);
}

HybridMachine::~HybridMachine() {
    if (activeBus == &bus) activeBus = nullptr;
}

void HybridMachine::step() {
    recent_[blocks % recent_.size()] = state.pc;
    ++blocks;
    if (state.pc == 0xac010000u) entered_ = true; // the game entry: the bootstrap is over
    if (onBlock) onBlock(state.pc);
    const bool idlePass = (state.pc & 0x1fffffffu) == kIdlePass, flagWait = (state.pc & 0x1fffffffu) == kFlagWait;
    const uint32_t started = state.pc;
    const auto field = bus.fields;
    const auto base = (state.pc & 0xe0000000u) | 0x0c010000u;
    outsideSteps_ = 1;
    const uint32_t word = ((state.pc & 0x1fffffffu) - 0x0c010000u) / 2;
    if (word < ran.size()) ran[word] = 1;
    if (word < native_.size() && !(state.pc & 1) && native_[word]) {
        state.site = 0; // validation probe: accesses of native functions belong to no instruction
        outsideSteps_ = native_[word](*this);
        ++nativeCalls;
    } else {
        // IB15.5: device accesses of the compiled game code must be native service sites;
        // native code (firmware calls, SDK functions, device ticks) uses the bus directly.
        const uint32_t pc = state.pc;
        const uint64_t before = bus.outsideContract;
        bus.guestAccess = true;
        const bool compiled = image::runBlock(state, bus, base);
        bus.guestAccess = false;
        if (!compiled && !firmware.dispatch(state, bus)) {
            bus.guestAccess = true;
            const bool outside = runOutsideImage();
            bus.guestAccess = false;
            if (!outside) interpretFallback();
        }
        if (bus.outsideContract != before) noteOutside(pc);
    }
    bus.tick(state, blockCycles_ * outsideSteps_);
    firmware.advance(bus, blockCycles_ * outsideSteps_);
    if (idlePass) {
        ++idlePasses;
        idle(idleCycles_);
    }
    // Not in the pass that ends a field: who drives the machine looks at it there.
    if (flagWait && state.pc == started && bus.fields == field && skipFlagWaits && !onBlock && !bus.onAccess) skipFlagWait(started);
}

void HybridMachine::skipFlagWait(uint32_t pc) {
    // The flag is in main memory, and still zero: after the last pass, a device can have changed it.
    if ((state.r[14] & 0x1fffffffu) >> 26 != 3 || state.r[14] >= 0xe0000000u || bus.read16(state.r[14])) return;
    const uint64_t now = bus.cycles(), due = bus.deviceDeadline();
    const uint64_t quiet = std::min(due > now ? due - now : 0, firmware.quietCycles());
    if (quiet <= blockCycles_) return;
    const uint64_t passes = std::min<uint64_t>((quiet - 1) / blockCycles_, 1u << 20);
    const auto cycles = unsigned(passes * blockCycles_);
    bus.tick(state, cycles); // before both deadlines: only the clocks move
    firmware.advance(bus, cycles);
    for (uint64_t i = 0; i < std::min<uint64_t>(passes, recent_.size()); ++i) recent_[(blocks + i) % recent_.size()] = pc;
    blocks += passes;
    skippedPasses += passes;
}

void HybridMachine::idle(unsigned cycles) {
    const uint32_t pc = state.pc;
    while (cycles && state.pc == pc) {
        if (bus.deviceDeadline() <= bus.cycles()) bus.tick(state, 0); // recomputes the deadline
        if (state.pc != pc) return;
        const uint64_t now = bus.cycles(), due = std::max(bus.deviceDeadline(), now + 1);
        const auto n = unsigned(std::min<uint64_t>(cycles, due - now));
        bus.tick(state, n);
        firmware.advance(bus, n);
        cycles -= n;
    }
}

void HybridMachine::noteOutside(uint32_t block) {
    if (outsideAccesses.size() >= 64) return;
    for (const auto& known : outsideAccesses) if (known.block == block) return;
    outsideAccesses.push_back({block, bus.outside});
}

void HybridMachine::boundary(uint32_t next, bool report) {
    state.pc = next;
    if (report && onBlock) onBlock(next); // validation: the same block sequence as the compiled code
    ++blocks;
    if (const uint32_t word = ((next & 0x1fffffffu) - 0x0c010000u) / 2; word < ran.size()) ran[word] = 1;
    bus.tick(state, blockCycles_);
    firmware.advance(bus, blockCycles_);
    while (state.pc != next) step(); // the interrupt handler, until its rte comes back here
}

void HybridMachine::callGuest(uint32_t target, uint32_t back) {
    const uint32_t sp = state.r[15];
    state.pr = back;
    boundary(target, false); // step() reports the callee's first block
    while (state.pc != back || state.r[15] != sp) step();
    if (onBlock) onBlock(back); // the caller's next block
}

void HybridMachine::replace(uint32_t address, NativeFunction function) {
    const uint32_t word = ((address & 0x1fffffffu) - 0x0c010000u) / 2;
    if (word >= image::wordCount) throw std::runtime_error("native function outside the compiled image");
    if (native_.size() < image::wordCount) native_.resize(image::wordCount, nullptr);
    native_[word] = function;
}

bool HybridMachine::copyIntact(const CodeCopy& c) {
    const uint32_t first = ((c.image & 0x1fffffffu) - 0x0c010000u) / 2;
    if (first + c.length / 2 > image::wordCount) return false;
    for (uint32_t i = 0; i < c.length / 2; ++i)
        if (bus.read16(c.ram + 2 * i) != image::words[first + i]) return false;
    return true;
}

unsigned HybridMachine::blockSteps(unsigned image, const uint16_t* words, uint32_t count, uint32_t index) {
    const auto [it, fresh] = stepCache_.try_emplace(uint64_t(image) << 32 | index, 0);
    if (!fresh) return it->second;
    using namespace hh::sh4;
    unsigned steps = 0;
    for (uint32_t i = index; i < count; ++i) {
        ++steps;
        const InstrInfo* info = lookup(words[i]);
        if (!info || info->has_delay_slot || info->fmt == OperandFmt::branch_disp8 || info->op == Op::OP_TRAPA ||
            info->op == Op::OP_SLEEP || (i + 1) % 128 == 0) // the generated block ends here (128-word pages)
            break;
    }
    it->second = uint16_t(steps);
    return steps;
}

bool HybridMachine::runOutsideImage() {
    const uint32_t region = state.pc & 0xe0000000u, phys = state.pc & 0x1fffffffu;
    // A routine copied from the boot file: the boot file's compiled code, mapped at the RAM address.
    for (const auto& c : copies_) {
        const uint32_t ram = c.ram & 0x1fffffffu;
        if (phys - ram >= c.length) continue;
        // Not the copy (yet): this RAM may still hold the bootstrap, checked below.
        if (!copyIntact(c)) break;
        ++copiedBlocks;
        const uint32_t first = ((c.image & 0x1fffffffu) - 0x0c010000u) / 2;
        outsideSteps_ = blockSteps(0, image::words, image::wordCount, first + (phys - ram) / 2);
        return image::runBlock(state, bus, region | (ram - ((c.image & 0x1fffffffu) - 0x0c010000u)));
    }
    // The IP.BIN bootstrap (loaded at 0x8c008000), compiled from the disc, until the game entry.
    if (bootstrap_.run && !entered_ && phys - 0x0c008000u < 2 * bootstrap_.count) {
        if (!bootstrapChecked_) {
            for (uint32_t i = 0; i < bootstrap_.count; ++i)
                if (bus.read16(0x8c008000u + 2 * i) != bootstrap_.words[i]) return false;
            bootstrapChecked_ = true;
        }
        if (bus.read16(state.pc) != bootstrap_.words[(phys - 0x0c008000u) / 2]) return false;
        ++bootstrapBlocks;
        outsideSteps_ = blockSteps(1, bootstrap_.words, bootstrap_.count, (phys - 0x0c008000u) / 2);
        return bootstrap_.run(state, bus, region | 0x0c008000u, UINT32_MAX);
    }
    return false;
}

std::string HybridMachine::describe(const std::exception& error) const {
    std::ostringstream out;
    out << error.what() << " at PC=" << std::hex << state.pc << " PR=" << state.pr << " SR=" << state.sr << std::dec
        << " after " << blocks << " blocks\nrecent:";
    for (size_t i = 0; i < recent_.size(); ++i) out << ' ' << std::hex << recent_[(blocks + i) % recent_.size()];
    return out.str();
}

void HybridMachine::attachFrames(port::FrameSink& sink) {
    struct Fields {
        std::vector<uint32_t> pixels;
        std::array<uint32_t, 0x800> before{}; // the registers of the display in the field before
        PictureFlow flow;
        bool between = false;
    };
    bus.onDisplay = [this, &sink, state = Fields{}](bool odd, const pvr::RegisterRead& now) mutable {
        constexpr uint32_t base = 0x005f8000, FB_R_SOF1 = 0x005f8050;
        const pvr::RegisterRead before = [&](uint32_t r) {
            const uint32_t i = (r - base) / 4;
            return i < state.before.size() ? state.before[i] : 0u;
        };
        // The pictures between two of the game (IB17.6): this field may show one of them, or the picture before.
        const bool between = bus.renderMiddle.load();
        if (between != state.between) state.flow = {};
        state.between = between;
        auto show = PictureFlow::Show::Now;
        if (between) {
            const uint64_t shown = state.flow.picture();
            show = state.flow.field(bus.pictureAt(now(FB_R_SOF1)), bus.middleFrom(now(FB_R_SOF1)));
            if (show == PictureFlow::Show::Previous && bus.pictureAt(before(FB_R_SOF1)) != shown) {
                show = PictureFlow::Show::Now; // the game already drew over it
                state.flow.caughtUp();
            }
        }
        const bool middle = show == PictureFlow::Show::Middle;
        const auto& regs = show == PictureFlow::Show::Previous ? before : now;
        const auto* high = middle ? bus.middleAt(regs(FB_R_SOF1)) : bus.highFrameAt(regs(FB_R_SOF1));
        int w = 0, h = 0;
        const bool visible = pvr::readFramebuffer(regs, middle && !high ? bus.middleVram() : bus.vram, odd, state.pixels, w, h);
        port::FrameView view;
        view.field = bus.displayField;
        if (visible) { view.width = w; view.height = h; view.rgba = state.pixels; }
        // Internal resolution: the field shows the frame just rendered in high resolution.
        if (visible && high) {
            view.width = int(high->width);
            view.height = int(high->height);
            // Only the lines that the console shows: the display ends before the picture does (478 of 480). One
            // field of an interlaced picture has half of them, and there the large picture is shown whole.
            const int lines = h * int(high->scale);
            if (lines < view.height && 2 * lines > view.height) view.height = lines;
            view.rgba = std::span(high->rgba).first(size_t(view.width) * size_t(view.height));
            view.content = high->serial;
            view.wide = high->side != 0;
        }
        sink.present(view);
        if (between) for (uint32_t i = 0; i < state.before.size(); ++i) state.before[i] = now(base + 4 * i);
    };
}

} // namespace ib::boot
