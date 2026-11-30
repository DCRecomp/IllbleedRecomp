// SPDX-License-Identifier: MIT
#pragma once

#include "legacy/aica/aica.hpp"
#include "legacy/boot/boot_bus.hpp"
#include "ib/port/port.hpp"
#include "legacy/firmware/boot_firmware.hpp"
#include "sh4/cpu.hpp"

#include <array>
#include <filesystem>
#include <set>
#include <string>

namespace ib::boot {

// Hybrid boot of the generated image (IB05/IB06): game code runs in the
// compiled C++ (ib::image::runBlock), hardware comes from the legacy
// providers, and code the game copies to RAM outside the image runs on the
// IB03 interpreter. The consumer links the generated image.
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

private:
    std::array<uint32_t, 16> recent_{};
};

} // namespace ib::boot
