// SPDX-License-Identifier: MIT
#pragma once

#include "system/aica/aica.hpp"
#include "system/bus/boot_bus.hpp"
#include "ib/port/port.hpp"
#include "system/firmware/boot_firmware.hpp"
#include "sh4/cpu.hpp"

#include <array>
#include <filesystem>
#include <functional>
#include <set>
#include <unordered_map>
#include <vector>
#include <string>

namespace ib::boot {

// Hybrid boot of the generated image (IB05/IB06): game code runs in the
// compiled C++ (ib::image::runBlock) and hardware comes from the legacy
// providers. Since IB15 the IP.BIN bootstrap, the routines copied to RAM and
// the sound driver also run compiled; the IB03 and ARM7 interpreters are the
// reference of the tests. The consumer links the generated images.
// A second compiled SH-4 image (the generated runBlock and its words).
struct CompiledImage {
    bool (*run)(hh::sh4::Sh4State&, hh::sh4::Sh4Bus&, uint32_t mappedBase, uint32_t stopBefore) = nullptr;
    const uint16_t* words = nullptr;
    uint32_t count = 0;
};
// A routine copied by the game from the boot file to RAM (addresses in any mirror).
struct CodeCopy {
    uint32_t ram, image, length;
};
// The USA edition copies code to the vector area (routine at 0x8c0df8a0): the
// return routine at VBR (0x8c00f400) and the handlers of the general exceptions
// (+0x100), TLB misses (+0x400) and interrupts (+0x600). IB15.3 report, section 3.
inline const std::vector<CodeCopy>& usCodeCopies() {
    static const std::vector<CodeCopy> copies{{0x8c00f400, 0x8c1045dc, 0x34},
                                              {0x8c00f500, 0x8c104548, 0x28},
                                              {0x8c00f800, 0x8c104548, 0x28},
                                              {0x8c00fa00, 0x8c104580, 0x50}};
    return copies;
}

class HybridMachine {
public:
    // Generated blocks do not report instruction counts; time advances by a
    // fixed cost per executed block or interpreted instruction. A block of this game has 9 to 11
    // instructions on average, and the processor starts up to two per cycle: 10 cycles. The 20 used
    // until IB15.5 left no time for the work of the busiest park scenes in one field (IB15.5b).
    static constexpr unsigned kBlockCycles = 10;
    // USA edition: the start of each pass of the endless loop that the game runs only while
    // nothing else is ready (the frame is done, it waits for the next field). IB15.5b.
    static constexpr uint32_t kIdlePass = 0x0c1005f8;
    static constexpr unsigned kIdleCycles = 12000; // 60 microseconds, about one video line
    // USA edition: a loop of one block that reads a flag in memory until the interrupt of a field sets it. A scene
    // that the game makes at 30 pictures a second spends half of its time there, a hundred thousand passes a field.
    static constexpr uint32_t kFlagWait = 0x0c05e67e;

    struct Inputs {
        // start.regs, start.ram and start.pvr at the game entry; empty to boot
        // from the disc through the firmware model (IP.BIN bootstrap first).
        std::filesystem::path entry;
        std::filesystem::path gdi;
        // Flash image; empty for a generated default flash (disc boot only).
        std::filesystem::path flash;
        // Flash bytes from a save store; used before `flash` when not empty.
        std::vector<uint8_t> flashImage;
        // Optional providers (IB07): a disc provider used instead of the GDI,
        // and the wall clock for the console clock (disc boot only).
        port::DiscSource* disc = nullptr;
        const port::Clock* clock = nullptr;
        // Compiled code outside the boot file (IB15). The product sets all three;
        // without them the validation build interprets that code.
        // The IP.BIN bootstrap compiled from the disc (ib::bootimage), until the game entry.
        CompiledImage bootstrap;
        // Routines the game copies from the boot file to RAM: they run as the
        // boot file's compiled code at the RAM address, after a check of the bytes.
        std::vector<CodeCopy> codeCopies;
        // The sound driver compiled at installation (ib::sound::runDriver).
        aica::Arm7::Compiled soundDriver = nullptr;
        // Device accesses outside the native services are errors (the tests); the game serves and
        // records them (outsideAccesses).
        bool strictContract = false;
        // Installs the native replacements of the SDK's hardware functions (ib::sdk::installUs).
        void (*sdk)(HybridMachine&) = nullptr;
        // Processor cycles charged per block (20 until IB15.5).
        unsigned blockCycles = kBlockCycles;
        // Cycles that each pass of the game's background loop waits (0 until IB15.5).
        unsigned idleCycles = kIdleCycles;
    };

    explicit HybridMachine(const Inputs& inputs);
    HybridMachine(const HybridMachine&) = delete;
    HybridMachine& operator=(const HybridMachine&) = delete;
    ~HybridMachine();

    // Runs one compiled block, firmware call or interpreted instruction
    // (with its delay slot), then advances devices and time.
    void step();
    // The RAM at the copy still holds the boot file's routine.
    bool copyIntact(const CodeCopy& copy);
    // IB15.5: the blocks whose device accesses went outside the native services, once each (at
    // most 64), with the last such access of the block.
    struct OutsideAccess { uint32_t block; BootBus::Outside access; };
    std::vector<OutsideAccess> outsideAccesses;
    // IB15: functions of the game's SDK replaced by native C++, by entry address. The native
    // function does the whole call (registers, memory, return to PR) and returns the number of
    // compiled blocks the original would have run, so the logical clock moves the same.
    using NativeFunction = unsigned (*)(HybridMachine&);
    void replace(uint32_t address, NativeFunction function);
    // A block boundary inside a native function: the clock moves one block, with PC at the
    // next block of the original. When an interrupt is accepted there, the game's handler runs
    // until it returns to that PC, as it would between two compiled blocks.
    void boundary(uint32_t nextPc, bool report = true);
    // A call from a native function into compiled game code (jsr): the caller's block ends at
    // the callee, which runs until it returns to `back` with the same stack pointer.
    void callGuest(uint32_t target, uint32_t back);
    uint64_t nativeCalls = 0;
    // IB16.2: when its size is that of the image, marks the words where a block of the game started.
    std::vector<uint8_t> ran;
    // Validation: called before each block with its PC.
    std::function<void(uint32_t pc)> onBlock;
    std::string describe(const std::exception& error) const;
    // Video adapter: every field is read from the framebuffer registers and
    // VRAM and handed to the sink (an empty view while the output is blanked).
    void attachFrames(port::FrameSink& sink);

    BootBus bus;
    aica::Aica aica{bus.soundRam};
    legacy::BootFirmware firmware;
    hh::sh4::Sh4State state;
    uint64_t blocks = 0, interpreted = 0;
    uint64_t idlePasses = 0;
    // The passes of kFlagWait that cannot see another value (no device works before them) are counted in `blocks` and
    // in the clock without running: the game ends every one of them in the same state. With onBlock or bus.onAccess, each one runs.
    bool skipFlagWaits = true;
    uint64_t skippedPasses = 0;
    std::set<uint32_t> interpretedPcs;
    // Blocks run from the compiled bootstrap and from code copied to RAM.
    uint64_t bootstrapBlocks = 0, copiedBlocks = 0;
    // Validation (IB15 probe): each interpreted instruction with its opcode.
    std::function<void(uint32_t pc, uint16_t opcode)> onInterpret;

private:
    unsigned blockCycles_, idleCycles_;
    // Advances the clock without running game code, device event by device event, until an
    // interrupt takes the processor.
    void idle(unsigned cycles);
    void skipFlagWait(uint32_t pc);
    std::array<uint32_t, 16> recent_{};
    CompiledImage bootstrap_;
    bool bootstrapChecked_ = false, entered_ = false;
    std::vector<CodeCopy> copies_;
    // Time of code outside the boot file (IB15): the interpreter charged kBlockCycles per
    // instruction (a branch with its delay slot counting once); the compiled blocks of
    // that code are charged the same, by a static count of the block's instructions.
    unsigned outsideSteps_ = 1;
    std::unordered_map<uint64_t, uint16_t> stepCache_;
    unsigned blockSteps(unsigned image, const uint16_t* words, uint32_t count, uint32_t index);
    bool runOutsideImage();
    std::vector<NativeFunction> native_; // by image word
    void noteOutside(uint32_t block);
    // Validation: the IB03 interpreter; product: an explicit error (IB15).
    void interpretFallback();
    // Validation: raw GDI tracks; product: an explicit error (the game reads its installed files).
    void openGdi(const std::filesystem::path& gdi);
};

} // namespace ib::boot
