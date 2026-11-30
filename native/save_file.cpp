// SPDX-License-Identifier: MIT
#include "ib/save_file.hpp"

#include <fstream>
#include <utility>

namespace ib::native {

std::error_code replaceSaveFile(const std::filesystem::path& path,
                                std::span<const std::byte> data) {
    if (path.filename().empty() || !std::in_range<std::streamsize>(data.size())) {
        return std::make_error_code(std::errc::invalid_argument);
    }

    auto staging = path;
    staging += ".staging";
    std::error_code error;
    if (!std::filesystem::create_directory(staging, error)) {
        return error ? error : std::make_error_code(std::errc::file_exists);
    }

    const auto temporary = staging / "payload";
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    if (file && !data.empty()) {
        file.write(reinterpret_cast<const char*>(data.data()),
                   static_cast<std::streamsize>(data.size()));
    }
    file.close();
    if (file) {
        std::filesystem::rename(temporary, path, error);
    } else {
        error = std::make_error_code(std::errc::io_error);
    }

    std::error_code cleanupError;
    std::filesystem::remove(temporary, cleanupError);
    std::filesystem::remove(staging, cleanupError);
    return error;
}

}
