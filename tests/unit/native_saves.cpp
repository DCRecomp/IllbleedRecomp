// SPDX-License-Identifier: MIT
// IB11: save store (recovery after a failed or torn write, integrity,
// migration) and the memory card protocol through the Maple bus.
#include "ib/save_store.hpp"
#include "legacy/boot/boot_bus.hpp"
#include "legacy/boot/vmu.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using ib::native::SaveStore;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; }
}
std::vector<uint8_t> image(uint8_t fill) { return std::vector<uint8_t>(4096, fill); }
void writeRaw(const fs::path& p, const std::vector<uint8_t>& d) {
    std::ofstream(p, std::ios::binary | std::ios::trunc).write(reinterpret_cast<const char*>(d.data()), std::streamsize(d.size()));
}
std::vector<uint8_t> readRaw(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
}

void testStore() {
    const fs::path dir = fs::temp_directory_path() / "ib-save-test";
    fs::remove_all(dir);
    SaveStore store(dir, "card", 0x31554d56, 4096);
    check(store.load().source == SaveStore::Source::Fresh, "empty store is fresh");
    check(!store.save(image(1)), "first save");
    auto l = store.load();
    check(l.source == SaveStore::Source::Current && l.data == image(1), "load current");
    check(!store.save(image(2)), "second save");
    check(store.load().data == image(2), "second generation loaded");
    std::vector<uint8_t> previous;
    std::string why;
    check(store.decode(readRaw(store.backup()), previous, why) && previous == image(1), "backup holds the previous generation");

    // Failed write: a leftover staging directory makes the replacement fail.
    fs::create_directory(fs::path(store.current().string() + ".staging"));
    check(bool(store.save(image(3))), "write failure is reported");
    fs::remove(fs::path(store.current().string() + ".staging"));
    l = store.load();
    check(l.source == SaveStore::Source::Current && l.data == image(2), "after a failed write the last valid save loads");

    // Torn write: the current file is truncated; the backup is used.
    auto torn = readRaw(store.current());
    torn.resize(torn.size() / 2);
    writeRaw(store.current(), torn);
    l = store.load();
    check(l.source == SaveStore::Source::Backup && l.data == image(2) && l.note.find("truncated") != std::string::npos,
          "torn current falls back to the backup");

    // Integrity: one flipped payload bit is a CRC mismatch.
    auto bad = store.encode(image(5));
    bad.back() ^= 1;
    check(!store.decode(bad, previous, why) && why == "CRC mismatch", "CRC detects corruption");
    auto other = store.encode(image(5));
    other[8] = 9; // version
    check(!store.decode(other, previous, why) && why.find("unsupported version") != std::string::npos, "unknown version rejected");
    SaveStore flashStore(dir, "card", 0x48534c46, 4096);
    check(!flashStore.decode(store.encode(image(5)), previous, why), "another save kind is rejected");

    // Both generations damaged: nothing valid, fresh start without touching the files.
    writeRaw(store.backup(), torn);
    check(store.load().source == SaveStore::Source::Fresh, "both generations invalid gives a fresh card");

    // Migration from a raw image (version 0).
    fs::remove_all(dir);
    fs::create_directories(dir);
    writeRaw(store.legacy(), image(7));
    l = store.load();
    check(l.source == SaveStore::Source::Migrated && l.data == image(7), "raw image migrated");
    l = store.load();
    check(l.source == SaveStore::Source::Current && l.data == image(7) && fs::exists(store.legacy()),
          "migrated container is current and the original stays");
    writeRaw(store.legacy(), std::vector<uint8_t>(100, 0));
    fs::remove(store.current());
    check(store.load().source == SaveStore::Source::Fresh, "raw image of the wrong size is not migrated");
    fs::remove_all(dir);
}

// Maple frames to port A through the bus: device request to the card, a
// four-phase block write, then a block read.
void testCardProtocol() {
    ib::boot::BootBus bus;
    ib::boot::VmuDevice vmu;
    bus.vmu = &vmu;
    hh::sh4::Sh4State cpu;
    cpu.set_sr(cpu.sr | hh::sh4::kSrBL);
    auto dma = [&](const std::vector<uint32_t>& frame, uint32_t replyAt) {
        uint32_t at = 0xac001000;
        bus.write32(at, 0x80000000u | uint32_t(frame.size() - 1)); // last frame, port A
        bus.write32(at + 4, replyAt);
        for (size_t i = 0; i < frame.size(); ++i) bus.write32(at + 8 + 4 * uint32_t(i), frame[i]);
        bus.write32(0xa05f6c04, 0x0c001000);
        bus.write32(0xa05f6c14, 1);
        bus.write32(0xa05f6c18, 1);
        for (int i = 0; i < 4000 && (bus.read32(0xa05f6c18) & 1); ++i) bus.tick(cpu, 1000);
    };
    // Controller reports the card in expansion slot 1.
    dma({0x00002001}, 0x0c002000);
    check(((bus.read32(0xac002000) >> 16) & 0xff) == 0x21, "controller reports the card in slot 1");
    dma({0x00000101}, 0x0c002000);
    check((bus.read32(0xac002000) & 0xff) == 5 && bus.read32(0xac002004) == 0x0e000000u, "card device status");
    dma({0x0000010a | (2u << 24), 0x02000000, 0}, 0x0c002000);
    check((bus.read32(0xac002000) & 0xff) == 8 && (bus.read32(0xac002008) & 0xffff) == 0xff, "card media info");
    // Block 5 in four phases of 128 bytes; the block/phase word is big-endian on the bus.
    for (uint32_t phase = 0; phase < 4; ++phase) {
        std::vector<uint32_t> frame{0x0000010c | (34u << 24), 0x02000000, (5u << 24) | (phase << 8)};
        for (uint32_t i = 0; i < 32; ++i) frame.push_back(0x01010101u * (phase * 32 + i));
        dma(frame, 0x0c002000);
        check((bus.read32(0xac002000) & 0xff) == 7, "block write phase " + std::to_string(phase));
    }
    check(vmu.dirty && vmu.blockWrites == 4 && vmu.flash[5 * 512] == 0 && vmu.flash[5 * 512 + 511] == 127, "card block written");
    dma({0x0000010b | (2u << 24), 0x02000000, 5u << 24}, 0x0c002000);
    check((bus.read32(0xac002000) & 0xff) == 8 && bus.read32(0xac00200c) == 0 && bus.read32(0xac002008 + 4 + 508) == 0x7f7f7f7fu,
          "card block read back");
    // Blank format: FAT marks the system and directory blocks, user blocks are free.
    const auto blank = ib::boot::VmuDevice::blank();
    auto fat = [&](int b) { return blank[254 * 512 + size_t(b) * 2] | blank[254 * 512 + size_t(b) * 2 + 1] << 8; };
    check(fat(255) == 0xfffa && fat(254) == 0xfffa && fat(253) == 252 && fat(241) == 0xfffa && fat(0) == 0xfffc && fat(199) == 0xfffc,
          "blank card file allocation table");
}
}

int main() {
    testStore();
    testCardProtocol();
    if (failures) return 1;
    std::cout << "native saves ok\n";
}
