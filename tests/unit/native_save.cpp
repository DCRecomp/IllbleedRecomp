// SPDX-License-Identifier: MIT
#include "ib/local_file.hpp"
#include "ib/save_file.hpp"

#include <array>
#include <filesystem>
#include <iostream>

int main() {
    using namespace ib::native;
    const std::filesystem::path save = "native-save-test.bin";
    const std::filesystem::path staging = "native-save-test.bin.staging";
    constexpr std::array original{std::byte{1}, std::byte{0}};
    constexpr std::array updated{std::byte{2}, std::byte{3}};
    std::array<std::byte, 2> loaded{};
    const auto hasBytes = [&](const auto& expected) {
        const auto read = readLocalFile(save, 0, loaded);
        return read.status == ReadStatus::complete && read.bytesRead == loaded.size() && loaded == expected;
    };
    if (replaceSaveFile(save, original) || !hasBytes(original)) return 1;

    if (!std::filesystem::create_directory(staging)) return 1;
    const auto writeError = replaceSaveFile(save, updated);
    std::filesystem::remove(staging);
    if (!writeError || !hasBytes(original)) {
        std::cerr << "failed save replaced valid data\n";
        return 1;
    }

    if (replaceSaveFile(save, updated) || !hasBytes(updated) || std::filesystem::exists(staging)) return 1;
    std::filesystem::remove(save);
}
