// SPDX-License-Identifier: MIT
#include "ib/local_file.hpp"

#include <fstream>
#include <utility>

namespace ib::native {

ReadResult readLocalFile(const std::filesystem::path& path, std::uint64_t offset,
                         std::span<std::byte> destination) {
    if (!std::in_range<std::streamoff>(offset) ||
        !std::in_range<std::streamsize>(destination.size())) {
        return {0, ReadStatus::error};
    }

    std::error_code error;
    const auto status = std::filesystem::status(path, error);
    if (status.type() == std::filesystem::file_type::not_found) return {0, ReadStatus::not_found};
    if (error || !std::filesystem::is_regular_file(status)) return {0, ReadStatus::error};

    std::ifstream file(path, std::ios::binary);
    if (!file) return {0, ReadStatus::error};
    if (destination.empty()) return {0, ReadStatus::complete};

    // Seeking beyond EOF is platform-dependent. Check the file length first.
    file.seekg(0, std::ios::end);
    const auto length = file.tellg();
    if (length == std::streampos(-1)) return {0, ReadStatus::error};
    if (static_cast<std::streamoff>(offset) >= length) return {0, ReadStatus::end_of_file};

    file.seekg(static_cast<std::streamoff>(offset));
    if (!file) return {0, ReadStatus::error};
    file.read(reinterpret_cast<char*>(destination.data()), static_cast<std::streamsize>(destination.size()));

    const auto bytesRead = static_cast<std::size_t>(file.gcount());
    if (file.bad()) return {bytesRead, ReadStatus::error};
    if (file.eof()) return {bytesRead, ReadStatus::end_of_file};
    return {bytesRead, file ? ReadStatus::complete : ReadStatus::error};
}

}
