// SPDX-License-Identifier: MIT
#pragma once

#include "ib/event_queue.hpp"
#include "ib/port/port.hpp"
#include "system/maple/vmu.hpp"
#include "system/pvr/middle_picture.hpp"
#include "system/pvr/pvr_render.hpp"
#include "system/pvr/pvr_ta.hpp"
#include "sh4/cpu.hpp"

#include <array>
#include <atomic>
#include <functional>
#include <future>
#include <stdexcept>
#include <vector>

namespace ib::boot {

// Optional AICA model. It receives the SH-4 view of the AICA registers
// (0x00700000-0x00707fff, including the sound-CPU reset register) and runs
// with SH-4 time.
class SoundCpu {
public:
    virtual ~SoundCpu() = default;
    virtual void reset() = 0;
    virtual void run(uint64_t sh4Cycles) = 0;
    virtual uint32_t readRegister(uint32_t offset, unsigned width) = 0;
    virtual void writeRegister(uint32_t offset, unsigned width, uint32_t value) = 0;
    // Level of the AICA interrupt line to Holly (external interrupt bit 1).
    virtual bool mainInterrupt() const = 0;
};

// Development bus for running the generated game blocks from the USA boot
// handoff. VRAM is kept in the linear (0x05000000) aperture's byte order.
class BootBus final : public hh::sh4::Sh4Bus {
public:
    BootBus();

    // Read freely; write VRAM only through the bus, which tracks what a render must copy.
    std::vector<uint8_t> ram, vram, soundRam;
    uint64_t vramWrites = 0, videoWrites = 0, renders = 0, fields = 0;
    double renderSeconds = 0, soundSeconds = 0; // host time spent rendering and running the AICA
    double textureSeconds = 0;                  // the part of the rendering spent on texture replacements
    SoundCpu* soundCpu = nullptr;
    // Called at the start of each vertical blank with the field parity.
    // VRAM and the registers are current (a render in flight completes first).
    std::function<void(bool oddField)> onVblank;
    // Display of each field (IB14 performance): the PVR registers as they were
    // at the field start, with VRAM holding the frames rendered until then.
    // With asyncRender, a field that starts while a render is in flight is
    // reported when that render completes, so the CPU does not wait for it;
    // the display is then at most one field late.
    std::function<void(bool oddField, const pvr::RegisterRead& regs)> onDisplay;
    uint64_t displayField = 0; // the field onDisplay reports
    // Called after each completed render with its statistics.
    std::function<void(const pvr::RenderStats&)> onRender;
    // Display list of each frame before it is rendered (IB13 comparisons).
    std::function<void(const pvr::DisplayList&)> onDisplayList;
    // Asked at each STARTRENDER for a change to that frame's command list (IB17); the change itself can run
    // on the render thread. Unset or empty: the console's frame.
    std::function<pvr::RenderEdit()> editRender;
    // Renderer of the command list; unset or failing frames use the software model.
    native::render::Backend* renderBackend = nullptr;
    native::render::TextureReplacer* renderTextures = nullptr;
    // Render beside the CPU: the frame is drawn on another thread from a copy
    // of VRAM and the registers, and written into VRAM at the next point that
    // can observe it (the next render, the field start, a CPU access to the
    // target, or finishRender). Off: each render completes at STARTRENDER.
    bool asyncRender = false;
    // Internal resolution (IB14): renders by a backend that supports it are drawn at
    // this many times the native size (1..4). The large picture of a render is kept
    // with the VRAM range it was written to; a CPU write or another render there discards it.
    // The game shows one buffer while it draws the other, so more than one is kept.
    std::atomic<unsigned> renderScale{1};
    // Smoothing, texture filter and contact shadow of the same pictures (IB17.4, native::render::Quality).
    std::atomic<unsigned> renderSamples{1}, renderAnisotropy{1};
    std::atomic<bool> renderContact{false};
    native::render::Quality renderQuality() const {
        return {renderScale.load(), renderSamples.load(), renderAnisotropy.load(), renderContact.load()};
    }
    // Columns added on each side of the picture (IB17.3, pvr::kWideSide for 16:9; 0: the console's 4:3). Only the
    // picture for the window changes; VRAM gets the 4:3 one.
    std::atomic<uint32_t> renderSide{0};
    // The pictures between two of the game (IB17.6): when the game takes two to four fields for a picture of the
    // screen, the render also draws the one at the middle of the way from the picture before. It never goes to VRAM.
    // With the card or by software. The field then waits for a render only when it shows that render's picture.
    std::atomic<bool> renderMiddle{false};
    uint64_t middles = 0;     // drawn
    double middleSeconds = 0; // host time spent on them
    // Why a second has fewer than 60: pictures of the screen by the fields that each took (index 0: more than five), and
    // the ones too different from the picture before.
    std::array<uint64_t, 6> pictureFields{};
    uint64_t middlesRefused = 0;
    struct HighFrame {
        std::vector<uint32_t> rgba;
        uint32_t width = 0, height = 0, scale = 1, side = 0, address = 0;
        uint64_t serial = 0;
    };
    // The large picture when the display reads from `address` (FB_R_SOF1), or nullptr.
    const HighFrame* highFrameAt(uint32_t address) const {
        const auto* k = keptAt(address);
        return k && !k->frame.rgba.empty() ? &k->frame : nullptr;
    }
    // With renderMiddle: what identifies the picture there (0 when it is not known), the picture that the one between
    // them comes from (0 without one), that picture when it is a large one, and the memory it is in otherwise.
    uint64_t pictureAt(uint32_t address) const { const auto* k = keptAt(address); return k ? k->id : 0; }
    uint64_t middleFrom(uint32_t address) const { const auto* k = keptAt(address); return k ? k->middleFrom : 0; }
    const HighFrame* middleAt(uint32_t address) const {
        const auto* k = keptAt(address);
        return k && k->middleFrom && !k->middle.rgba.empty() ? &k->middle : nullptr;
    }
    const std::vector<uint8_t>& middleVram() const { return middleVram_; }
    void finishRender(unsigned reason = 0);
    // Native timer service (IB15, the SDK's timer functions): channel 0 counting down from
    // 0xffffffff at the CPU clock / 256, as the SDK sets it up.
    void timerStartChannel0();
    uint32_t timerCount0();
    uint8_t timerStartBits() { runTimers(); return timerStart_; }
    // Native G2 service (IB15, the SDK's G2 functions): the FIFO status the SDK polls and the
    // suspend flag of each G2 DMA channel.
    uint32_t sbFifoStatus() { return holly(0x005f688c); }
    uint32_t g2DmaStatus(unsigned channel) { return holly(0x005f7800 + (channel & 3) * 0x20 + 0x18); }
    void g2Protection(uint32_t value) { holly(0x005f78bc) = value; calmUntil_ = 0; }
    // Native Maple service (IB15, the SDK's Maple driver): the values its registers held, the
    // start of a transfer of the frame list at an address, and whether one is running.
    void mapleSet(uint32_t offset, uint32_t value) { holly(0x005f6c00 + offset) = value; calmUntil_ = 0; }
    uint32_t mapleStatus() { return holly(0x005f6c18); }
    void mapleTransfer(uint32_t frames);
    void g2DmaEnable(unsigned channel, uint32_t value) { holly(0x005f7800 + (channel & 3) * 0x20 + 0x14) = value; calmUntil_ = 0; }
    // Starts a G2 DMA transfer with the values the SDK writes, in its order (enable off, the
    // G2 address, the system address, the length, the direction, the trigger select, enable on,
    // start); the transfer itself is the same as before.
    void g2DmaStart(unsigned channel, uint32_t g2Address, uint32_t systemAddress, uint32_t length, uint32_t direction,
                    uint32_t trigger);
    // Native sound area service (IB15, the SDK's G2 copies): the sound RAM, the sound registers,
    // the clock and the bus probes of the G2 area, by G2 address (0x00600000-0x01ffffff).
    uint32_t soundAreaRead(uint32_t address, unsigned width);
    void soundAreaWrite(uint32_t address, unsigned width, uint32_t value);
    // Native interrupt status (IB15): SB_ISTNRM as read, and the acknowledge of bits.
    uint32_t irqNormalStatus();
    void irqAcknowledge(uint32_t bits);
    void g2DmaSuspend(unsigned channel, uint32_t value) {
        if (channel > 3) throw std::runtime_error("G2 DMA channel out of range");
        holly(0x005f7800 + channel * 0x20 + 0x1c) = value;
        calmUntil_ = 0;
    }
    // Why the CPU waited for a render in flight (0 other, 1 next render,
    // 2 field start, 3 CPU access to the target) and the host time waited.
    std::array<uint64_t, 4> renderJoins{};
    double renderWaitSeconds = 0;
    ~BootBus() override;
    // Controllers: a standard controller answers on every port the pad
    // provider reports as connected. Unset: one idle controller on port A.
    port::PadSource* pad = nullptr;
    // Memory card in the first expansion slot of port A (IB11); none when unset.
    VmuDevice* vmu = nullptr;
    // Diagnostic trace of register accesses (kind 1 read, 2 write).
    std::function<void(unsigned kind, unsigned width, uint32_t address, uint32_t value)> onAccess;
    // Validation probe (IB15.5): onAccess also sees VRAM, the TA, the sound RAM and the store queues.
    bool traceAll = false;
    // Hardware contract (IB15.5): compiled game code (guestAccess, set by the machine while it
    // runs) reaches the devices only through native service sites (serviceRead/serviceWrite). With
    // strictContract (the tests) a device access outside them is an explicit error; without it (the
    // game) it is served and counted, and `outside` holds the last one for the log.
    struct Outside { uint32_t address = 0; unsigned width = 0; bool writing = false; };
    Outside outside;
    bool strictContract = false;
    bool guestAccess = false;
    uint64_t outsideContract = 0;
    // Event trace (IB09): CPU cycle and the Holly interrupt bits that rose.
    struct TraceEntry { uint64_t cycle; uint32_t bits; bool operator==(const TraceEntry&) const = default; };
    std::vector<TraceEntry>* trace = nullptr;

    uint8_t read8(uint32_t a) override;
    uint16_t read16(uint32_t a) override;
    uint32_t read32(uint32_t a) override;
    void write8(uint32_t a, uint8_t v) override;
    void write16(uint32_t a, uint16_t v) override;
    void write32(uint32_t a, uint32_t v) override;
    // IB15: the game's device accesses compiled as native service operations (services.hpp).
    // The address must belong to the service; these are the product's only way to the devices.
    uint32_t serviceRead(uint32_t id, unsigned width, uint32_t addr) override;
    void serviceWrite(uint32_t id, unsigned width, uint32_t addr, uint32_t value) override;
    uint64_t serviceCalls = 0;
    std::array<uint64_t, 32> serviceHits{}; // by service id (services.hpp); 0: an unknown one

    void prefetch(uint32_t a);
    // Advances time and the devices after each compiled block. Nothing can happen
    // before calmUntil_, so most calls only add the cycles and check the pending
    // interrupt against SR.
    void tick(hh::sh4::Sh4State& state, unsigned cpuCycles) {
        cycles_ += cpuCycles;
        if (cycles_ >= calmUntil_) runDevices(cpuCycles);
        if (irqPriority_ && !(state.sr & hh::sh4::kSrBL) && irqPriority_ > ((state.sr >> 4) & 15)) acceptInterrupt(state);
    }
    // Validation (IB15.4): the cycle of the next device work. ib15_refs clears it to run the
    // devices after every block, and postpones it as the negative case.
    uint64_t& deviceDeadline() { return calmUntil_; }
    uint32_t reg(uint32_t physical) { return holly(physical); }
    // Sets the AICA real-time clock (seconds since 1950-01-01) at the current time.
    void setClock(uint32_t seconds) { rtc_ = seconds; rtcBase_ = cycles_; }
    uint32_t clockSeconds() const { return rtc_ + uint32_t((cycles_ - rtcBase_) / 200000000); }
    // Restores the PVR register block (0x005f8000-0x005f9fff) captured at the game entry.
    void restorePvrRegisters(const uint32_t* words, size_t count);
    uint64_t cycles() const { return cycles_; }
    bool soundReset() const { return soundControl_ & 1; }

private:
    struct Timer {
        uint32_t reload = 0xffffffff, count = 0xffffffff;
        uint16_t control = 0;
        unsigned remainder = 0;
    };
    std::array<Timer, 3> timers_{};
    uint8_t timerStart_ = 1, timerOutput_ = 0;
    std::array<uint32_t, 0x3800 / 4> holly_{};
    std::array<uint32_t, 17> dmac_{};
    std::array<uint32_t, 4> intc_{};
    std::array<uint32_t, 2> qacr_{};
    std::array<uint32_t, 16> queues_{};
    uint32_t mmucr_ = 0, ccr_ = 0, pctra_ = 0xa03f0, pdtra_ = 0;
    std::array<uint32_t, 16> ccn_{}; // other CCN registers (PTEH, PTEL, TTB, TEA, TRA, EXPEVT, PTEA...)
    std::array<uint8_t, 0x2000> onChipRam_{}; // operand cache used as RAM (CCR.ORA)
    uint32_t onChipOffset(uint32_t a) const { return ((a >> ((ccr_ & 0x80) ? 13 : 1)) & 0x1000) | (a & 0xfff); }
    uint32_t soundControl_ = 0;
    uint32_t intevt_ = 0;
    uint16_t scifFcr_ = 0;
    uint64_t cycles_ = 0;
    // First cycle at which a device can change state (a sample boundary, an event,
    // a timer overflow, a line interrupt or the field end), and the interrupt that
    // waits for SR. Register writes set calmUntil_ to 0, so the next tick recomputes both.
    uint64_t calmUntil_ = 0;
    unsigned irqPriority_ = 0;
    uint32_t irqEvent_ = 0;
    uint64_t timersAt_ = 0, soundAt_ = 0; // cycle up to which the timers and the AICA ran
    void runDevices(unsigned cpuCycles);
    void runTimers();
    void startField();
    void acceptInterrupt(hh::sh4::Sh4State& state);
    // tick() counters: start and index of the current field, sample phase,
    // and the cached cycle offsets of the two line interrupts.
    uint64_t fieldStart_ = 0, fieldIndex_ = 0;
    uint32_t soundPhase_ = 0;
    uint32_t spgKey_ = 0xffffffffu, spgLines_ = 0;
    std::array<uint64_t, 2> spgAt_{UINT64_MAX, UINT64_MAX};
    uint32_t rtc_ = 0;
    uint64_t rtcBase_ = 0;
    native::BasicEventQueue<uint64_t> events_; // device tasks by deadline in CPU cycles
    std::vector<std::pair<uint32_t, std::vector<uint32_t>>> mapleOut_;
    pvr::TaDecoder ta_;
    std::array<uint32_t, 8> taUnit_{};
    unsigned taWords_ = 0;

    void contract(uint32_t a, unsigned width, bool writing);
    void serviceContract(uint32_t id, uint32_t a, unsigned width, bool writing);
    uint32_t traceRead(uint32_t a, unsigned width);
    void traceWrite(uint32_t a, unsigned width, uint32_t v);
    uint32_t read(uint32_t a, unsigned width);
    void write(uint32_t a, unsigned width, uint32_t v);
    uint32_t& holly(uint32_t physical);
    uint32_t lineCount();
    void raise(uint32_t bits) {
        if (!bits) return;
        const uint32_t rising = bits & ~holly(0x005f6900);
        holly(0x005f6900) |= bits;
        calmUntil_ = 0;
        if (trace && rising) trace->push_back({cycles_, rising});
    }
    void schedule(uint64_t delay, uint32_t kind) {
        events_.schedule(cycles_ + delay, kind);
        calmUntil_ = 0;
    }
    void runEvent(uint32_t kind);
    void mapleDma();
    std::vector<uint32_t> mapleReply(uint32_t bus, const uint32_t* frame, uint32_t words);
    void g2Dma(unsigned channel);
    void channel2Dma();
    void taWrite(uint32_t physical, uint32_t value);
    void textureWrite(uint32_t physical, unsigned width, uint32_t value);
    void startRender();
    void completeRender(const pvr::RenderStats& stats, double seconds);
    // Render in flight (asyncRender).
    std::future<void> renderJob_;
    bool renderPending_ = false, renderAnywhere_ = false;
    uint32_t renderFirst_ = 0, renderLast_ = 0;
    std::vector<uint8_t> renderVram_;
    std::array<uint32_t, 0x800> renderRegs_{};
    std::vector<uint32_t> renderPixels_, renderHigh_;
    native::render::Quality renderJobQuality_;
    uint32_t renderJobSide_ = 0;
    struct KeptHigh {
        HighFrame frame, middle;
        uint64_t id = 0, middleFrom = 0;
        bool valid = false;
        uint32_t first = 0, last = 0;
    };
    std::array<KeptHigh, 3> high_;
    uint64_t highSerial_ = 0;
    const KeptHigh* keptAt(uint32_t address) const {
        for (const auto& k : high_)
            if (k.valid && k.frame.address == (address & 0x7fffff)) return &k;
        return nullptr;
    }
    // The picture between the last one and the one that starts now.
    struct Middle {
        std::shared_ptr<const pvr::DisplayList> before; // without it: none is drawn
        uint64_t from = 0;
        bool refused = false, drawn = false;
        std::vector<uint32_t> pixels, high;
        pvr::RenderStats stats;
        double seconds = 0;
    } middle_;
    std::vector<uint8_t> middleVram_; // the console-size ones, where the game's own are in VRAM
    std::shared_ptr<const pvr::DisplayList> lastList_; // of the last picture of the screen
    uint64_t lastListField_ = 0, lastPicture_ = 0;
    bool renderScreen_ = false, renderKept_ = false;
    void prepareMiddle(const std::shared_ptr<const pvr::DisplayList>& list, const pvr::RegisterRead& regs);
    void drawMiddle(const pvr::DisplayList& list, const pvr::RegisterRead& regs, const std::vector<uint8_t>& memory,
                    const pvr::RenderStats& real, const native::render::Quality& quality, const pvr::RenderEdit& edit, uint32_t side);
    void dropHigh(uint32_t first, uint32_t last) {
        for (auto& k : high_) k.valid = k.valid && (last <= k.first || first >= k.last);
    }
    void keepHigh(std::vector<uint32_t>& rgba, const pvr::RenderStats& stats, const pvr::RegisterRead& regs);
    // Field display waiting for the render in flight.
    bool displayPending_ = false, displayOdd_ = false;
    uint64_t displayPendingField_ = 0;
    std::array<uint32_t, 0x800> displayRegs_{};
    static bool shows(const std::array<uint32_t, 0x800>& regs, uint32_t first, uint32_t last);
    void showDisplay(uint64_t field, bool odd, const std::array<uint32_t, 0x800>& regs);
    pvr::RenderStats renderStats_;
    double renderJobSeconds_ = 0;
    // VRAM pages written since the last render took its copy.
    static constexpr uint32_t vramPage = 16384;
    std::vector<uint8_t> vramDirty_;
    void copyVram();
    void dirtyVram(uint32_t offset) {
        touchVram(offset);
        vramDirty_[offset / vramPage] = 1;
    }
    // The render in flight ends before the CPU reads or writes where it goes.
    void joinVram(uint32_t offset) {
        if (renderPending_ && (renderAnywhere_ || (offset >= renderFirst_ && offset < renderLast_))) finishRender(3);
    }
    void touchVram(uint32_t offset) {
        joinVram(offset);
        dropHigh(offset, offset + 1);
    }
    // TA YUV converter: 4:2:0 macroblocks (384 bytes) to YUV422 texels.
    std::array<uint8_t, 384> yuvBlock_{};
    uint32_t yuvFill_ = 0, yuvDest_ = 0, yuvX_ = 0, yuvY_ = 0, yuvWidth_ = 0, yuvHeight_ = 0, yuvBlocks_ = 0;
    void yuvInit();
    void yuvWrite(uint32_t value);
    void yuvMacroblock();
};

} // namespace ib::boot
