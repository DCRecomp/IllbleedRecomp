// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>

namespace ib::native {

enum class ReadStatus { complete, end_of_file, not_found, error };

struct ReadResult {
    std::size_t bytesRead;
    ReadStatus status;
};

// Reads from a byte offset. When the read ends early, only bytesRead bytes
// at the start of the destination contain new data.
ReadResult readLocalFile(const std::filesystem::path& path, std::uint64_t offset,
                         std::span<std::byte> destination);

}
