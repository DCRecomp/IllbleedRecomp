// SPDX-License-Identifier: MIT
#include "gdi_disc.hpp"
#include "system/firmware/boot_firmware.hpp"

#include <algorithm>
#include <iomanip>
#include <stdexcept>

namespace ib::legacy {

GdiDisc::GdiDisc(const std::filesystem::path& path) : path_(path) {
    std::ifstream gdi(path);
    unsigned count = 0;
    if (!(gdi >> count) || count < 1 || count > 99) throw std::runtime_error("invalid GDI track count");
    for (unsigned i = 1; i <= count; ++i) {
        uint64_t lba;
        uint32_t number = 0, control = 0;
        Track t;
        std::string filename;
        if (!(gdi >> number >> lba >> control >> t.sectorBytes >> std::quoted(filename) >> t.offset) || number != i ||
            lba > 0xffffff - 150 || (control != 0 && control != 4) || (t.sectorBytes != 2352 && t.sectorBytes != 2048))
            throw std::runtime_error("invalid GDI track descriptor");
        auto rel = std::filesystem::u8path(filename);
        if (rel.empty() || rel.has_parent_path() || rel.has_root_name() || rel == "." || rel == ".." ||
            filename.find(':') != std::string::npos)
            throw std::runtime_error("invalid GDI track name");
        t.stream.open(path.parent_path() / rel, std::ios::binary | std::ios::ate);
        const auto end = t.stream.tellg();
        if (end < 0 || t.offset >= static_cast<uint64_t>(end)) throw std::runtime_error("invalid GDI track file");
        const uint64_t size = static_cast<uint64_t>(end) - t.offset;
        const uint64_t sectors = size / t.sectorBytes;
        t.info.number = number;
        t.info.fad = static_cast<uint32_t>(lba) + 150;
        t.info.data = control == 4;
        if (size % t.sectorBytes || sectors > 0xffffff - t.info.fad ||
            (!tracks_.empty() && t.info.fad < tracks_.back().info.fad + tracks_.back().info.length))
            throw std::runtime_error("invalid GDI track extent");
        t.info.length = static_cast<uint32_t>(sectors);
        tracks_.push_back(std::move(t));
    }
}

std::vector<port::DiscTrack> GdiDisc::tracks() const {
    std::vector<port::DiscTrack> out;
    for (const auto& t : tracks_) out.push_back(t.info);
    return out;
}

port::SectorRead GdiDisc::read(uint32_t fad, uint32_t count, std::span<uint8_t> out) {
    port::SectorRead r;
    if (out.size() < size_t(count) * 2048) { r.status = port::ReadStatus::Failed; return r; }
    for (uint32_t i = 0; i < count; ++i, ++fad) {
        auto t = std::find_if(tracks_.begin(), tracks_.end(), [&](const Track& track) {
            return track.info.data && fad >= track.info.fad && fad - track.info.fad < track.info.length;
        });
        if (t == tracks_.end()) { r.status = port::ReadStatus::OutOfRange; return r; }
        // Mode 1 raw sectors carry 16 bytes of sync and header before the user data.
        const auto pos = t->offset + uint64_t(fad - t->info.fad) * t->sectorBytes + (t->sectorBytes == 2352 ? 16 : 0);
        t->stream.clear();
        t->stream.seekg(static_cast<std::streamoff>(pos));
        if (!t->stream.read(reinterpret_cast<char*>(out.data() + size_t(i) * 2048), 2048)) {
            r.status = port::ReadStatus::Failed;
            return r;
        }
        ++r.sectors;
    }
    return r;
}

std::string GdiDisc::describe() const { return "gdi:" + path_.filename().string(); }

void mountGdi(BootFirmware& firmware, const std::filesystem::path& gdi) {
    firmware.adoptDisc(std::make_unique<GdiDisc>(gdi));
}
} // namespace ib::legacy
