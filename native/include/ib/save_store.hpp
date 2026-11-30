// SPDX-License-Identifier: MIT
#pragma once
// Saves (IB11): one save image (a memory card, the console flash) kept as
// <name>.sav, a versioned container with a CRC-32 of the payload, plus the
// previous valid generation as <name>.sav.bak. A save replaces the file
// atomically after copying the current valid one to the backup, so a failed
// or torn write always leaves a valid generation to load. A raw image of the
// expected size (<name>.bin, version 0) is migrated on load.
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <system_error>
#include <vector>

namespace ib::native {

uint32_t crc32(std::span<const uint8_t> data);

class SaveStore {
public:
    enum class Source { Current, Backup, Migrated, Fresh };
    struct Loaded {
        std::vector<uint8_t> data; // empty when Fresh
        Source source = Source::Fresh;
        std::string note;          // why a fallback was used
    };
    static constexpr uint32_t kVersion = 1;

    SaveStore(std::filesystem::path dir, std::string name, uint32_t kind, size_t size);
    Loaded load();
    std::error_code save(std::span<const uint8_t> data);

    std::filesystem::path current() const { return dir_ / (name_ + ".sav"); }
    std::filesystem::path backup() const { return dir_ / (name_ + ".sav.bak"); }
    std::filesystem::path legacy() const { return dir_ / (name_ + ".bin"); }

    // Container encoding, exposed for tests.
    std::vector<uint8_t> encode(std::span<const uint8_t> data) const;
    bool decode(std::span<const uint8_t> file, std::vector<uint8_t>& data, std::string& why) const;

private:
    std::filesystem::path dir_;
    std::string name_;
    uint32_t kind_;
    size_t size_;
};

} // namespace ib::native
