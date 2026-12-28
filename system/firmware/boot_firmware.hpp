// SPDX-License-Identifier: MIT
#pragma once

#include "ib/port/port.hpp"
#include "sh4/cpu.hpp"

#include <array>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace ib::legacy {

// The game asked for the console's menu (its exit): the game program closes, saving as usual.
struct ReturnToConsole : std::runtime_error { using std::runtime_error::runtime_error; };

// High-level firmware calls for the GD-ROM boot path. Sector data is always
// read from the user's local tracks. Time is measured in SH-4 clock cycles.
class BootFirmware {
public:
    // Disc provider owned by the caller, or (adoptDisc) by the firmware.
    void setDisc(port::DiscSource& disc);
    void adoptDisc(std::unique_ptr<port::DiscSource> disc);
    port::DiscSource* disc() const { return disc_; }
    void loadFlash(const std::filesystem::path& path);
    void setFlash(std::vector<uint8_t> image);
    const std::vector<uint8_t>& flash() const { return flash_; }
    // Reads 2048-byte user data sectors from the mounted data tracks.
    void readData(uint32_t fad, uint32_t count, uint8_t* out);
    // FAD of the first high-density data track (IP.BIN and the file system).
    uint32_t highDensityFad() const;
    // Size in sectors of the boot file loaded by the disc boot (SYS_MISC init).
    void setBootSectors(uint32_t sectors) { bootSectors_ = sectors; }
    bool dispatch(hh::sh4::Sh4State& state, hh::sh4::Sh4Bus& bus);
    void advance(hh::sh4::Sh4Bus& bus, uint64_t cycles) {
        clock_ += cycles;
        if (remaining_ && clock_ >= due_) finishReads(bus);
    }
    // Cycles that advance() can take before it has something to do.
    uint64_t quietCycles() const { return !remaining_ ? UINT64_MAX : due_ > clock_ ? due_ - clock_ : 0; }

private:
    std::unique_ptr<port::DiscSource> ownedDisc_;
    port::DiscSource* disc_ = nullptr;
    std::vector<port::DiscTrack> tracks_;
    std::vector<uint8_t> flash_;
    void flashCall(hh::sh4::Sh4State& state, hh::sh4::Sh4Bus& bus);
    void systemCall(hh::sh4::Sh4State& state, hh::sh4::Sh4Bus& bus);
    void miscCall(hh::sh4::Sh4State& state, hh::sh4::Sh4Bus& bus);
    uint32_t bootSectors_ = 0;
    // Drive mode (REQ_MODE/SET_MODE) and audio position state.
    std::array<uint32_t, 4> mode_{0, 0xb4, 0x19, 0x08};
    uint32_t driveStatus_ = 1; // paused
    std::array<uint32_t, 4> params_{}, result_{};
    uint32_t nextId_ = 2, activeId_ = 0, command_ = 0, status_ = 0;
    void finishReads(hh::sh4::Sh4Bus& bus);
    uint32_t remaining_ = 0, readFad_ = 0, destination_ = 0;
    uint64_t clock_ = 0, due_ = 0;
    void execute(hh::sh4::Sh4Bus& bus);
    void copySectors(hh::sh4::Sh4Bus& bus, uint32_t count);
    void writeToc(hh::sh4::Sh4Bus& bus, uint32_t area, uint32_t dest) const;
};
}
