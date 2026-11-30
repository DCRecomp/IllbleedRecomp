// SPDX-License-Identifier: MIT
// IB08 validation host: extracts the ISO 9660 files of the user's disc,
// writes the disc index, then compares every sector of every data track read
// through the native file provider with the raw tracks of the GDI.
#include "ib/port/file_disc.hpp"
#include "legacy/firmware/gdi_disc.hpp"

#include <cstring>
#include <filesystem>
#include <iostream>
#include <vector>

namespace fs = std::filesystem;
using namespace ib::port;

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: ib_us_file_disc GDI OUTPUT_DIR\n";
        return 2;
    }
    try {
        const fs::path out = argv[2];
        ib::legacy::GdiDisc gdi(argv[1]);
        if (!fs::exists(out / "disc.index")) {
            const auto index = scanDisc(gdi);
            extractFiles(gdi, index, out / "files");
            saveIndex(index, out / "disc.index");
        }
        auto index = loadIndex(out / "disc.index");
        const size_t files = index.files.size(), metadata = index.metadata.size();
        FileTreeDisc native(out / "files", index);
        std::vector<uint8_t> a(64 * 2048), b(64 * 2048);
        uint64_t sectors = 0, mismatches = 0, gaps = 0, failures = 0;
        for (const auto& t : gdi.tracks()) {
            if (!t.data) continue;
            for (uint32_t fad = t.fad; fad < t.fad + t.length; fad += 64) {
                const uint32_t n = std::min<uint32_t>(64, t.fad + t.length - fad);
                const auto ra = gdi.read(fad, n, a), rb = native.read(fad, n, b);
                if (ra.status != ReadStatus::Ok || rb.status != ReadStatus::Ok || ra.sectors != n || rb.sectors != n) {
                    ++failures;
                    continue;
                }
                for (uint32_t i = 0; i < n; ++i) {
                    ++sectors;
                    if (std::memcmp(&a[size_t(i) * 2048], &b[size_t(i) * 2048], 2048) != 0) {
                        if (mismatches < 8) std::cout << "mismatch at FAD " << fad + i << '\n';
                        ++mismatches;
                    }
                }
            }
        }
        // Sectors of the high-density track that belong to no file and no metadata.
        for (const auto& t : index.tracks) {
            if (!t.data || t.fad < 45150) continue;
            std::vector<bool> used(t.length, false);
            for (const auto& [fad, s] : index.metadata) if (fad >= t.fad && fad - t.fad < t.length) used[fad - t.fad] = true;
            for (const auto& f : index.files)
                for (uint32_t i = 0; i < (f.size + 2047) / 2048; ++i)
                    if (f.fad + i - t.fad < t.length) used[f.fad + i - t.fad] = true;
            for (bool u : used) gaps += !u;
        }
        std::cout << "files=" << files << " metadata_sectors=" << metadata << " sectors_compared=" << sectors
                  << " mismatches=" << mismatches << " read_failures=" << failures << " unmapped_sectors=" << gaps << '\n';
        return mismatches || failures || !sectors ? 1 : 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
