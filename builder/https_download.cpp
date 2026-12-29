// SPDX-License-Identifier: MIT
#include "https_download.hpp"

#include "ib/https_get.hpp"

#include <fstream>
#include <stdexcept>

namespace ib::builder {
namespace fs = std::filesystem;

void downloadHttps(const std::string& url, const fs::path& file, uint64_t size, const std::function<bool()>& cancelled,
                   const std::function<void(uint64_t)>& progress) {
    try {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        if (!out) throw std::runtime_error("the file could not be created");
        uint64_t received = 0;
        const auto write = [&](const char* bytes, size_t count) {
            out.write(bytes, std::streamsize(count));
            if (!out) throw std::runtime_error("the file could not be written; check the free space on the disk");
            if (progress) progress(received += count);
        };
        native::httpsGet(url, L"Illbleed-Recompiler", {size}, write, cancelled);
        out.close();
        if (!out) throw std::runtime_error("the file could not be written; check the free space on the disk");
    } catch (...) {
        std::error_code ignored;
        fs::remove(file, ignored);
        throw;
    }
}

} // namespace ib::builder
