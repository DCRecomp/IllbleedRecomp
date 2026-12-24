// SPDX-License-Identifier: MIT
#include "boot_firmware.hpp"

#include <algorithm>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace ib::legacy {
namespace {
constexpr uint32_t idle = 0, busy = 1, complete = 2, error = UINT32_MAX;
constexpr uint32_t sectorBytes = 2048;
constexpr uint32_t dmaGroup = 5;

uint64_t readDelay(uint32_t sectors) {
    return sectors > dmaGroup ? 1'000'000u : 2ull * sectorBytes * sectors;
}

[[noreturn]] void unsupported(const char* call, uint32_t value) {
    std::ostringstream message;
    message << call << " 0x" << std::hex << value;
    throw std::runtime_error(message.str());
}
}

void BootFirmware::adoptDisc(std::unique_ptr<port::DiscSource> disc) {
    if (status_ != idle) throw std::logic_error("disc command pending");
    ownedDisc_ = std::move(disc);
    setDisc(*ownedDisc_);
}

void BootFirmware::setDisc(port::DiscSource& disc) {
    if (status_ != idle) throw std::logic_error("disc command pending");
    disc_ = &disc;
    tracks_ = disc.tracks();
}

void BootFirmware::writeToc(hh::sh4::Sh4Bus& bus, uint32_t area, uint32_t dest) const {
    if (tracks_.empty()) throw std::runtime_error("GD-ROM boot requires a mounted GDI");
    std::array<uint32_t, 102> toc;
    toc.fill(UINT32_MAX);
    const port::DiscTrack *first = nullptr, *last = nullptr;
    auto control = [](const port::DiscTrack& t) { return t.data ? 4u : 0u; };
    for (const auto& t : tracks_) {
        // GD-ROMs switch from the low-density area at LBA 45000.
        if (area != static_cast<uint32_t>(t.fad >= 45150)) continue;
        if (!first) first = &t;
        last = &t;
        toc[t.number - 1] = ((control(t) << 4 | 1u) << 24) | t.fad;
    }
    if (first) {
        toc[99] = ((control(*first) << 4 | 1u) << 24) | (first->number << 16);
        toc[100] = ((control(*last) << 4 | 1u) << 24) | (last->number << 16);
        toc[101] = ((control(*last) << 4 | 1u) << 24) | (last->fad + last->length);
    }
    for (uint32_t i = 0; i < toc.size(); ++i) bus.write32(dest + 4 * i, toc[i]);
}

void BootFirmware::copySectors(hh::sh4::Sh4Bus& bus, uint32_t count) {
    std::array<uint8_t, sectorBytes> userData;
    for (uint32_t i = 0; i < count; ++i) {
        const auto r = disc_->read(readFad_, 1, userData);
        if (r.status == port::ReadStatus::OutOfRange) {
            remaining_ = 0;
            result_[0] = 3;
            status_ = error;
            return;
        }
        if (r.status != port::ReadStatus::Ok) throw std::runtime_error("GD-ROM sector read failed");
        for (auto byte : userData) bus.store8(destination_++, byte);
        ++readFad_;
        --remaining_;
        result_[2] += sectorBytes;
    }
    status_ = remaining_ ? busy : complete;
}

void BootFirmware::finishReads(hh::sh4::Sh4Bus& bus) {
    while (remaining_ && clock_ >= due_) {
        copySectors(bus, std::min(remaining_, dmaGroup));
        due_ += readDelay(remaining_);
    }
}

void BootFirmware::execute(hh::sh4::Sh4Bus& bus) {
    switch (command_) {
    case 0x18: // Initialize drive
        break;
    case 0x28: { // Driver version, fixed-length string ending with revision byte
        constexpr std::string_view version = "GDC Version 1.10 1999-03-31";
        uint32_t dest = params_[0];
        for (char ch : version) bus.write8(dest++, static_cast<uint8_t>(ch));
        bus.write8(dest, 2);
        break;
    }
    case 0x13:
        writeToc(bus, params_[0], params_[1]);
        break;
    case 0x10: case 0x11:
        if (tracks_.empty()) throw std::runtime_error("GD-ROM boot requires a mounted GDI");
        readFad_ = params_[0] & 0xffffff;
        remaining_ = params_[1];
        destination_ = params_[2];
        if (remaining_) {
            if (command_ == 0x10) copySectors(bus, remaining_);
            else due_ = clock_ + readDelay(remaining_);
            return;
        }
        break;
    case 0x1e: // REQ_MODE: speed, standby, read flags, retry
        for (uint32_t i = 0; i < 4; ++i) bus.write32(params_[0] + 4 * i, mode_[i]);
        result_[2] = 0xa;
        break;
    case 0x1f: // SET_MODE
        mode_ = params_;
        result_[2] = 0xa;
        break;
    case 0x16: driveStatus_ = 1; break; // PAUSE
    case 0x17: driveStatus_ = 3; break; // RELEASE
    case 0x1b: driveStatus_ = 1; break; // SEEK
    case 0x21: driveStatus_ = 0; break; // STOP (standby)
    case 0x24: // REQ_STAT: status/repeat, track, FAD with control, index
        bus.write32(params_[0], driveStatus_ == 0 ? 1 : driveStatus_);
        bus.write32(params_[1], 1);
        bus.write32(params_[2], (0x4u << 24) | 0);
        bus.write32(params_[3], 1);
        result_[2] = 0xa;
        break;
    default:
        unsupported("unsupported GD-ROM command", command_);
    }
    status_ = complete;
}

void BootFirmware::setFlash(std::vector<uint8_t> image) {
    if (image.size() != 128 * 1024) throw std::runtime_error("expected a 128 KiB flash image");
    flash_ = std::move(image);
}

uint32_t BootFirmware::highDensityFad() const {
    for (const auto& t : tracks_)
        if (t.fad >= 45150 && t.data) return t.fad;
    throw std::runtime_error("no high-density data track");
}

void BootFirmware::readData(uint32_t fad, uint32_t count, uint8_t* out) {
    if (!disc_) throw std::runtime_error("no disc");
    const auto r = disc_->read(fad, count, std::span<uint8_t>(out, size_t(count) * sectorBytes));
    if (r.status != port::ReadStatus::Ok) throw std::runtime_error("sector outside the data tracks");
}

void BootFirmware::loadFlash(const std::filesystem::path& path) {
    constexpr size_t size = 128 * 1024;
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file || file.tellg() != std::streamoff(size))
        throw std::runtime_error("expected a 128 KiB flash snapshot");
    std::vector<uint8_t> bytes(size);
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), bytes.size()))
        throw std::runtime_error("failed to read flash snapshot");
    flash_ = std::move(bytes);
}

void BootFirmware::flashCall(hh::sh4::Sh4State& state, hh::sh4::Sh4Bus& bus) {
    const auto arg = state.r[4], dest = state.r[5], count = state.r[6];
    state.r[0] = UINT32_MAX;
    switch (state.r[7]) {
    case 0: {
        struct Partition { uint32_t offset, length; };
        constexpr Partition partitions[] = {
            {0x1a000, 0x2000}, {0x18000, 0x2000}, {0x1c000, 0x4000},
            {0x10000, 0x8000}, {0x00000, 0x10000}
        };
        if (arg >= std::size(partitions)) break;
        bus.write32(dest, partitions[arg].offset);
        bus.write32(dest + 4, partitions[arg].length);
        state.r[0] = 0;
        break;
    }
    case 1:
        if (flash_.empty()) throw std::runtime_error("flash read requires a local flash snapshot");
        if (arg > flash_.size() || count > flash_.size() - arg) break;
        for (uint32_t i = 0; i < count; ++i) bus.write8(dest + i, flash_[arg + i]);
        state.r[0] = 0;
        break;
    case 2: // Write: flash cells only clear bits. The local snapshot file is not modified.
        if (flash_.empty()) throw std::runtime_error("flash write requires a local flash snapshot");
        if (arg > flash_.size() || count > flash_.size() - arg) break;
        for (uint32_t i = 0; i < count; ++i) flash_[arg + i] &= bus.read8(dest + i);
        state.r[0] = count;
        break;
    case 3: { // Delete a partition by its start offset
        if (flash_.empty()) throw std::runtime_error("flash delete requires a local flash snapshot");
        constexpr std::pair<uint32_t, uint32_t> parts[] = {
            {0x1a000, 0x2000}, {0x18000, 0x2000}, {0x1c000, 0x4000}, {0x10000, 0x8000}, {0x00000, 0x10000}};
        for (const auto& [offset, length] : parts)
            if (offset == arg) { std::fill_n(flash_.begin() + offset, length, uint8_t(0xff)); state.r[0] = 0; }
        break;
    }
    default:
        unsupported("unsupported flash function", state.r[7]);
    }
    state.pc = state.pr;
}

void BootFirmware::systemCall(hh::sh4::Sh4State& state, hh::sh4::Sh4Bus& bus) {
    switch (state.r[7]) {
    case 0: // SYSINFO_INIT: system id and properties from the flash system partition
        if (flash_.empty()) throw std::runtime_error("SYSINFO_INIT requires a local flash snapshot");
        for (uint32_t i = 0; i < 24; ++i) {
            uint8_t v = 0;
            if (i < 8) v = flash_[0x1a056 + i];
            else if (i < 13) v = flash_[0x1a000 + i - 8];
            bus.write8(0x8c000068 + i, v);
        }
        state.r[0] = 0;
        break;
    case 2: // SYSINFO_ICON
        state.r[0] = state.r[4] > 9 ? UINT32_MAX : 704;
        break;
    case 3: // SYSINFO_ID
        state.r[0] = 0x8c000068;
        break;
    default:
        unsupported("unsupported system function", state.r[7]);
    }
    state.pc = state.pr;
}

void BootFirmware::miscCall(hh::sh4::Sh4State& state, hh::sh4::Sh4Bus& bus) {
    switch (state.r[4]) {
    case 0: // Normal initialisation: GD-ROM DMA start after the boot file, interrupt mask, border colour.
        bus.write32(0xa05f7404, 0x0c010000 + bootSectors_ * 2048);
        bus.write32(0xa05f6910, 0);
        state.r[0] = 0x00c0bebc;
        bus.write32(0xa05f8040, state.r[0]);
        break;
    case 2: { // Check disc: reload part of the IP.BIN bootstrap
        std::vector<uint8_t> data(7 * 2048);
        readData(highDensityFad(), 7, data.data());
        for (size_t i = 0; i < data.size(); ++i) bus.write8(0x8c008100 + uint32_t(i), data[i]);
        state.r[0] = 0;
        break;
    }
    case 1: // Return to the console's menu (the two exits of the routine at 0x8c0d5a94).
    case 3:
        throw ReturnToConsole("the game returned to the console menu");
    default:
        unsupported("unsupported system misc function", state.r[4]);
    }
    state.pc = state.pr;
}

bool BootFirmware::dispatch(hh::sh4::Sh4State& state, hh::sh4::Sh4Bus& bus) {
    const uint32_t entry = state.pc & 0x1fffffff;
    if (entry == 0x0c001008 && (state.pc >> 29 == 4 || state.pc >> 29 == 5 || state.pc >> 29 == 0)) {
        miscCall(state, bus);
        return true;
    }
    if (entry == 0x0c001000 && (state.pc >> 29 == 4 || state.pc >> 29 == 5 || state.pc >> 29 == 0)) {
        systemCall(state, bus);
        return true;
    }
    if (state.pc == 0x8c001004 || state.pc == 0xac001004 || state.pc == 0x0c001004) {
        flashCall(state, bus);
        return true;
    }
    // HLE entry published in the system-area vector 0x8c0000bc by the
    // captured boot firmware. Require a memory alias in the SH-4 RAM region.
    if (state.pc != 0x8c001006 && state.pc != 0xac001006 && state.pc != 0x0c001006)
        return false;
    if (state.r[6] != 0) unsupported("unsupported GD-ROM service", state.r[6]);
    const uint32_t arg = state.r[4], buffer = state.r[5];
    auto& ret = state.r[0];
    switch (state.r[7]) {
    case 0: // Submit command
        if (status_ != idle) { ret = 0; break; }
        command_ = arg;
        params_.fill(0);
        result_.fill(0);
        if (buffer)
            for (uint32_t i = 0; i < params_.size(); ++i) params_[i] = bus.read32(buffer + 4 * i);
        if (!nextId_ || nextId_ == UINT32_MAX) nextId_ = 1;
        ret = activeId_ = nextId_++;
        status_ = busy;
        break;
    case 1: // Get command status. Consume completion once, for its owner only.
        for (uint32_t i = 0; i < result_.size(); ++i) bus.write32(buffer + 4 * i, result_[i]);
        ret = status_;
        if (status_ == complete || status_ == error) {
            if (arg != activeId_) ret = idle;
            else { status_ = idle; activeId_ = 0; }
        }
        break;
    case 2: // Execute queued operations. DMA finishes as clock cycles elapse.
        if (status_ == busy && !remaining_) execute(bus);
        break;
    case 3: // Boot initializes the drive after the firmware loaded the executable.
        status_ = idle;
        remaining_ = activeId_ = 0;
        result_.fill(0);
        break;
    case 4:
        if (tracks_.empty()) throw std::runtime_error("GD-ROM boot requires a mounted GDI");
        bus.write32(arg, 1);
        bus.write32(arg + 4, 0x80);
        ret = 0;
        break;
    default:
        unsupported("unsupported GD-ROM function", state.r[7]);
    }
    state.pc = state.pr;
    return true;
}
}
