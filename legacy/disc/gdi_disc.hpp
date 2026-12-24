// SPDX-License-Identifier: MIT
#pragma once

#include "ib/port/port.hpp"

#include <filesystem>
#include <fstream>
#include <vector>

namespace ib::legacy {
class BootFirmware;

// Disc provider over the raw tracks of a GDI descriptor (Mode 1 data tracks
// of 2048 or 2352 bytes per sector, audio tracks listed but not readable).
class GdiDisc final : public port::DiscSource {
public:
    explicit GdiDisc(const std::filesystem::path& gdi);
    std::vector<port::DiscTrack> tracks() const override;
    port::SectorRead read(uint32_t fad, uint32_t count, std::span<uint8_t> out) override;
    std::string describe() const override;

private:
    struct Track {
        port::DiscTrack info;
        uint32_t sectorBytes = 0;
        uint64_t offset = 0;
        std::ifstream stream;
    };
    std::filesystem::path path_;
    std::vector<Track> tracks_;
};

// Validation and tools (IB15): the firmware service reading raw GDI tracks.
void mountGdi(BootFirmware& firmware, const std::filesystem::path& gdi);
} // namespace ib::legacy
