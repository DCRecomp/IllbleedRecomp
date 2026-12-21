// SPDX-License-Identifier: MIT
// IB07: port boundaries with synthetic providers. No game data.
#include "ib/port/file_disc.hpp"
#include "ib/port/providers.hpp"
#include "legacy/firmware/gdi_disc.hpp"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

namespace fs = std::filesystem;
using namespace ib::port;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; }
}

// Sectors 100..109 where every byte is (fad + salt).
class MemoryDisc final : public DiscSource {
public:
    explicit MemoryDisc(uint8_t salt, uint32_t corrupt = 0) : salt_(salt), corrupt_(corrupt) {}
    std::vector<DiscTrack> tracks() const override { return {{1, 100, 10, true}}; }
    SectorRead read(uint32_t fad, uint32_t count, std::span<uint8_t> out) override {
        SectorRead r;
        for (uint32_t i = 0; i < count; ++i, ++fad) {
            if (fad < 100 || fad >= 110) { r.status = ReadStatus::OutOfRange; return r; }
            std::memset(out.data() + size_t(i) * 2048, uint8_t(fad + salt_), 2048);
            if (fad == corrupt_) out[size_t(i) * 2048 + 7] ^= 1;
            ++r.sectors;
        }
        return r;
    }
    std::string describe() const override { return "memory"; }

private:
    uint8_t salt_;
    uint32_t corrupt_;
};

void testMeterAndShadow() {
    MemoryDisc a(0), same(0), broken(0, 104);
    std::vector<uint8_t> buffer(4 * 2048);
    MeteredDisc metered(a);
    check(metered.read(100, 4, buffer).sectors == 4 && buffer[2048] == 101, "metered read forwards data");
    check(metered.read(108, 4, buffer).status == ReadStatus::OutOfRange, "metered read forwards errors");
    check(metered.stats().calls == 2 && metered.stats().units == 6 && metered.stats().failures == 1, "disc meter counts");
    ShadowDisc equal(a, same);
    equal.read(100, 4, buffer);
    check(equal.stats().mismatches == 0 && !equal.firstMismatch(), "shadow with equal providers");
    ShadowDisc differ(a, broken);
    differ.read(102, 4, buffer);
    check(differ.stats().mismatches == 1 && differ.firstMismatch() == 104u && buffer[2 * 2048 + 7] == 104,
          "shadow reports the differing sector and returns the primary bytes");
}

void testPadFramesClockStore() {
    int n = 0;
    FunctionPad script([&] { PadState s; if (++n > 2) s.buttons = PadStart; return s; });
    MeteredPad pad(script);
    check(pad.connected(0) && !pad.connected(1), "pad port");
    pad.poll(0); pad.poll(0); pad.poll(0); pad.poll(0);
    check(pad.stats().calls == 4 && pad.stats().units == 1, "pad meter counts state changes");
    MeteredFrames frames;
    const std::vector<uint32_t> pixels(4, 0xff00ff00u);
    frames.present({1, 2, 2, pixels});
    frames.present({2, 0, 0, {}});
    check(frames.stats().calls == 2 && frames.stats().units == 1, "frame meter counts visible fields");
    check(FixedClock(1234).secondsSince1950() == 1234 && HostClock().secondsSince1950() > 2'200'000'000u,
          "clocks (host clock after 2019)");
    const fs::path dir = fs::temp_directory_path() / "ib-port-store-test";
    fs::remove_all(dir);
    DirectoryStore store(dir);
    const std::vector<uint8_t> blob{1, 2, 3, 4};
    check(!store.load("missing.bin"), "store reports missing blobs");
    check(store.store("flash.bin", blob) && store.load("flash.bin") == blob, "store round trip");
    check(store.store("flash.bin", std::vector<uint8_t>{9}) && store.load("flash.bin") == std::vector<uint8_t>{9},
          "store replaces the previous blob");
    fs::remove_all(dir);
}

void testGdiProvider() {
    // Two tracks: a 2352-byte Mode 1 data track at LBA 0 (3 sectors) and an audio track.
    const fs::path dir = fs::temp_directory_path() / "ib-gdi-test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    {
        std::ofstream t1(dir / "t1.bin", std::ios::binary);
        for (int s = 0; s < 3; ++s) {
            std::vector<char> raw(2352, 0);
            std::memset(raw.data() + 16, 'A' + s, 2048);
            t1.write(raw.data(), std::streamsize(raw.size()));
        }
        std::ofstream t2(dir / "t2.raw", std::ios::binary);
        std::vector<char> audio(2352 * 2, 0x55);
        t2.write(audio.data(), std::streamsize(audio.size()));
        std::ofstream gdi(dir / "disc.gdi");
        gdi << "2\n1 0 4 2352 t1.bin 0\n2 3 0 2352 t2.raw 0\n";
    }
    {
    ib::legacy::GdiDisc disc(dir / "disc.gdi"); // closes its track files at the end of this block
    const auto tracks = disc.tracks();
    check(tracks.size() == 2 && tracks[0].fad == 150 && tracks[0].length == 3 && tracks[0].data && !tracks[1].data,
          "gdi tracks");
    std::vector<uint8_t> buffer(3 * 2048);
    const auto r = disc.read(150, 3, buffer);
    check(r.status == ReadStatus::Ok && r.sectors == 3 && buffer[0] == 'A' && buffer[2 * 2048 + 100] == 'C',
          "gdi user data of Mode 1 sectors");
    const auto partial = disc.read(152, 2, buffer);
    check(partial.status == ReadStatus::OutOfRange && partial.sectors == 1 && buffer[0] == 'C',
          "gdi partial read stops at the end of the data track");
    check(disc.read(153, 1, buffer).status == ReadStatus::OutOfRange, "gdi audio sectors are not data");
    }
    fs::remove_all(dir);
}

void testFileTreeDisc() {
    const fs::path dir = fs::temp_directory_path() / "ib-file-disc-test";
    fs::remove_all(dir);
    fs::create_directories(dir / "files" / "DATA");
    std::vector<uint8_t> content(5000);
    for (size_t i = 0; i < content.size(); ++i) content[i] = uint8_t(i * 7);
    auto writeFile = [&](size_t bytes) {
        std::ofstream f(dir / "files" / "DATA" / "A.BIN", std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(content.data()), std::streamsize(bytes));
    };
    writeFile(content.size());
    DiscIndex index;
    index.tracks = {{1, 990, 120, true}};
    index.files = {{"DATA/A.BIN", 1000, 5000}};
    index.metadata[999].fill(0x5a);
    saveIndex(index, dir / "disc.index");
    FileTreeDisc disc(dir / "files", loadIndex(dir / "disc.index"));
    std::vector<uint8_t> out(3 * 2048, 0xee);
    check(disc.read(999, 1, out).status == ReadStatus::Ok && out[0] == 0x5a && out[2047] == 0x5a, "file disc metadata sector");
    const auto r = disc.read(1000, 3, out);
    check(r.status == ReadStatus::Ok && r.sectors == 3 && std::memcmp(out.data(), content.data(), 5000) == 0 &&
          out[5000] == 0 && out[3 * 2048 - 1] == 0, "file disc file sectors, last one padded with zeros");
    // Sector by sector (read-ahead), in order, backwards and again after a jump.
    for (const uint32_t fad : {1000u, 1001u, 1002u, 1001u, 1002u, 1000u, 1001u}) {
        std::fill(out.begin(), out.end(), uint8_t(0xee));
        const size_t at = size_t(fad - 1000) * 2048, bytes = std::min<size_t>(2048, 5000 - at);
        check(disc.read(fad, 1, out).status == ReadStatus::Ok && std::memcmp(out.data(), content.data() + at, bytes) == 0 &&
              (bytes == 2048 || (out[bytes] == 0 && out[2047] == 0)), "file disc single sectors");
    }
    check(disc.read(1050, 1, out).status == ReadStatus::Ok && out[0] == 0 && out[2047] == 0, "file disc unmapped sector");
    check(disc.read(1200, 1, out).status == ReadStatus::OutOfRange, "file disc outside the data tracks");
    writeFile(3000); // short file
    const auto partial = disc.read(1000, 2, out);
    check(partial.status == ReadStatus::Failed && partial.sectors == 1, "file disc short file fails at the missing sector");
    fs::remove(dir / "files" / "DATA" / "A.BIN");
    check(disc.read(1000, 1, out).status == ReadStatus::Failed && disc.missingReads() == 1, "file disc missing file");
    DiscIndex unsafe = index;
    unsafe.files[0].path = "../A.BIN";
    saveIndex(unsafe, dir / "unsafe.index");
    bool rejected = false;
    try { loadIndex(dir / "unsafe.index"); } catch (const std::exception&) { rejected = true; }
    check(rejected, "disc index rejects paths outside the tree");
    fs::remove_all(dir);
}
}

int main() {
    try {
        testMeterAndShadow();
        testPadFramesClockStore();
        testGdiProvider();
        testFileTreeDisc();
    } catch (const std::exception& e) {
        std::cerr << "FAIL: exception " << e.what() << '\n';
        return 1;
    }
    if (failures) return 1;
    std::cout << "port boundaries ok\n";
}
