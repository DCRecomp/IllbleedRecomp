// SPDX-License-Identifier: MIT
#pragma once

#include "legacy/boot/boot_bus.hpp"
#include "legacy/firmware/boot_firmware.hpp"
#include "sh4/cpu.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ib::legacy {

// Console flash with the factory partition (USA, English, NTSC), the
// block-allocation headers and the system settings block. rtcSeconds counts
// from 1950-01-01; consoleId fills the 8-byte system identifier.
std::vector<uint8_t> makeDefaultFlash(uint32_t rtcSeconds, uint64_t consoleId);

// Writes the clock into the system settings block, as the firmware does at power-on.
void stampSettings(std::vector<uint8_t>& flash, uint32_t rtcSeconds);

// Latest valid copy of a logical block in a block-allocated flash partition.
bool readFlashBlock(const std::vector<uint8_t>& flash, uint32_t partition, uint32_t size, uint16_t id,
                    std::array<uint8_t, 64>& out);

// IP.BIN (16 sectors) and the boot file it names, read from the ISO 9660
// volume of the first high-density data track.
struct DiscBoot {
    std::vector<uint8_t> ipBin, bootFile;
    std::string bootName;
};
DiscBoot readDiscBoot(BootFirmware& firmware);

// Leaves memory, devices and the CPU as the HLE firmware does before the
// IP.BIN bootstrap at 0xAC008300: system area, firmware vectors, IP.BIN and
// the boot file read from the mounted disc, system information and the
// documented post-boot registers.
void prepareDiscBoot(boot::BootBus& bus, BootFirmware& firmware, hh::sh4::Sh4State& state, boot::SoundCpu& sound);

} // namespace ib::legacy
