// SPDX-License-Identifier: MIT
#pragma once

#include "legacy/aica/aica.hpp"
#include "legacy/boot/boot_bus.hpp"
#include "ib/port/port.hpp"
#include "legacy/firmware/boot_firmware.hpp"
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
// The two interrupt routines of the USA edition (IB15 inventory): copied from
// the boot file to the vector area, at 0x8c00f400 and 0x8c00fa00.
inline const std::vector<CodeCopy>& usCodeCopies() {
    static const std::vector<CodeCopy> copies{{0x8c00f400, 0x8c1045dc, 0x34}, {0x8c00fa00, 0x8c104580, 0x50}};
    return copies;
}

class HybridMachine {
public:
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
    };
    // Generated blocks do not report instruction counts; time advances by a
    // fixed cost per executed block or interpreted instruction.
    static constexpr unsigned kBlockCycles = 20;

    explicit HybridMachine(const Inputs& inputs);
    HybridMachine(const HybridMachine&) = delete;
    HybridMachine& operator=(const HybridMachine&) = delete;
    ~HybridMachine();

    // Runs one compiled block, firmware call or interpreted instruction
    // (with its delay slot), then advances devices and time.
    void step();
    std::string describe(const std::exception& error) const;
    // Video adapter: every field is read from the framebuffer registers and
    // VRAM and handed to the sink (an empty view while the output is blanked).
    void attachFrames(port::FrameSink& sink);

    BootBus bus;
    aica::Aica aica{bus.soundRam};
    legacy::BootFirmware firmware;
    hh::sh4::Sh4State state;
    uint64_t blocks = 0, interpreted = 0;
    std::set<uint32_t> interpretedPcs;
    // Blocks run from the compiled bootstrap and from code copied to RAM.
    uint64_t bootstrapBlocks = 0, copiedBlocks = 0;
    // Validation (IB15 probe): each interpreted instruction with its opcode.
    std::function<void(uint32_t pc, uint16_t opcode)> onInterpret;

private:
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
    bool copyIntact(const CodeCopy& copy);
    // Anything not compiled runs on the IB03 interpreter and is counted.
    void interpretFallback();
};

} // namespace ib::boot
