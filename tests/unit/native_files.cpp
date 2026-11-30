// SPDX-License-Identifier: MIT
#include "ib/local_file.hpp"

#include <array>
#include <iostream>
#include <limits>

int main() {
    using ib::native::readLocalFile;
    using ib::native::ReadStatus;
    constexpr auto file = "local-file.txt";
    std::array<std::byte, 4> bytes{};

    const auto full = readLocalFile(file, 0, bytes);
    if (full.status != ReadStatus::complete || full.bytesRead != 4 ||
        bytes != std::array{std::byte{'A'}, std::byte{'B'}, std::byte{'C'}, std::byte{'D'}}) {
        std::cerr << "full read mismatch\n";
        return 1;
    }

    const auto partial = readLocalFile(file, 4, bytes);
    if (partial.status != ReadStatus::end_of_file || partial.bytesRead != 2 ||
        bytes != std::array{std::byte{'\r'}, std::byte{'\n'}, std::byte{'C'}, std::byte{'D'}}) {
        std::cerr << "partial binary read mismatch\n";
        return 1;
    }
    if (readLocalFile(file, 6, bytes).status != ReadStatus::end_of_file ||
        readLocalFile(file, 1000, bytes).status != ReadStatus::end_of_file ||
        readLocalFile(file, 0, {}).status != ReadStatus::complete ||
        readLocalFile("local-file-missing.txt", 0, bytes).status != ReadStatus::not_found ||
        readLocalFile(".", 0, bytes).status != ReadStatus::error ||
        readLocalFile(file, std::numeric_limits<std::uint64_t>::max(), bytes).status != ReadStatus::error) {
        std::cerr << "file read status mismatch\n";
        return 1;
    }
}
