// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <vector>

namespace ib::boot {

// Visual Memory unit on a controller expansion slot (IB11): storage, LCD and
// clock functions of the Maple protocol over a 128 KiB flash image.
class VmuDevice {
public:
    static constexpr size_t kSize = 128 * 1024;
    // Formatted, empty card: root block 255, FAT 254, directory 253-241, 200 user blocks.
    static std::vector<uint8_t> blank();

    VmuDevice() : flash(blank()) {}
    // Replies to one Maple frame addressed to the unit. clockSeconds counts from 1950-01-01.
    std::vector<uint32_t> reply(const uint32_t* frame, uint32_t words, uint32_t clockSeconds);

    std::vector<uint8_t> flash;
    uint64_t blockReads = 0, blockWrites = 0; // storage reads and writes
    bool dirty = false;         // written since the last save
};

} // namespace ib::boot
