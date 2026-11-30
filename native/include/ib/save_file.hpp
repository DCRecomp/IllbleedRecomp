// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <span>
#include <system_error>

namespace ib::native {

// Writes a complete replacement beside the destination before publishing it.
// A concurrent writer or a leftover staging directory returns an error.
std::error_code replaceSaveFile(const std::filesystem::path& path,
                                std::span<const std::byte> data);

}
