// SPDX-License-Identifier: MIT
#pragma once
// Native disc provider (IB08): the game's data sectors are served from the
// files of the disc's ISO 9660 volume, extracted to the host, plus a small
// index with the tracks and the sectors that belong to no file (system area,
// volume descriptors, path tables and directories).
#include "ib/port/port.hpp"

#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace ib::port {

struct DiscFile {
    std::string path; // relative, '/' separated, without ";1"
    uint32_t fad = 0, size = 0;
};

struct DiscIndex {
    std::vector<DiscTrack> tracks;
    std::vector<DiscFile> files;                                  // sorted by FAD
    std::map<uint32_t, std::array<uint8_t, 2048>> metadata;       // sectors outside files
};

// Walks the ISO 9660 volume that starts at the first high-density data track.
DiscIndex scanDisc(DiscSource& disc);
// Writes every file of the index under root (directories created as needed).
void extractFiles(DiscSource& disc, const DiscIndex& index, const std::filesystem::path& root);
void saveIndex(const DiscIndex& index, const std::filesystem::path& path);
DiscIndex loadIndex(const std::filesystem::path& path);

// Sectors from the extracted files. A sector inside a data track that holds
// no file and no metadata reads as zeros. A missing or short file makes the
// read fail at the first sector it cannot supply; the last sector of a file
// is padded with zeros after the file's size.
class FileTreeDisc final : public DiscSource {
public:
    FileTreeDisc(std::filesystem::path root, DiscIndex index);
    // From now on the files at these paths have other bytes (IB17-L: the texts in another language). Only what the
    // disc says about these files changes: a file that still fits stays where it is, and one that grew goes to the
    // largest space of the disc that belongs to no file. Throws, with nothing changed, when a file is not on the
    // disc or does not fit.
    void replace(std::map<std::string, std::vector<uint8_t>> files);
    // CRC-32 of the replaced files, with their paths; 0 when none is.
    uint32_t replacedIdentity() const;
    std::vector<DiscTrack> tracks() const override { return index_.tracks; }
    SectorRead read(uint32_t fad, uint32_t count, std::span<uint8_t> out) override;
    std::string describe() const override { return "files:" + root_.filename().string(); }
    uint64_t missingReads() const { return missing_; }

private:
    std::filesystem::path root_;
    DiscIndex index_;
    uint64_t missing_ = 0;
    std::map<std::string, std::vector<uint8_t>> replaced_;
    // Read-ahead: the game asks for one sector at a time, and each request would
    // otherwise open the file again. Holds bytes of the file at FAD `aheadFile_`
    // and serves only the sector that follows the last one read, so a repeated
    // read sees the file as it is now.
    std::vector<uint8_t> ahead_;
    uint32_t aheadFile_ = 0;
    uint64_t aheadOffset_ = 0, aheadNext_ = 0;
    bool readSector(uint32_t fad, uint8_t* out);
};

} // namespace ib::port
