// SPDX-License-Identifier: MIT
#include "disc_boot.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <stdexcept>
#include <string>

namespace ib::legacy {
namespace {
constexpr uint32_t kBlock = 64, kFirmwareOpcode = 0x085b;
constexpr uint32_t kFactory = 0x1a000, kUser = 0x1c000, kUserSize = 0x4000;
constexpr uint32_t kGame = 0x10000, kGameSize = 0x8000, kUnknown = 0x00000, kUnknownSize = 0x10000;

uint16_t crc(const uint8_t* block) {
    int n = 0xffff;
    for (int i = 0; i < 62; ++i) {
        n ^= block[i] << 8;
        for (int c = 0; c < 8; ++c) n = n & 0x8000 ? (n << 1) ^ 4129 : n << 1;
    }
    return uint16_t(~n & 0xffff);
}
int userBlocks(uint32_t size) {
    const int physical = int(size / kBlock), bitmaps = int((size + kBlock * 8 * 64 - 1) / (kBlock * 8 * 64));
    return physical - bitmaps - 1;
}
bool allocated(const uint8_t* bitmap, int phys) {
    const int index = (phys - 1) % int(kBlock * 8);
    return !(bitmap[index / 8] & (0x80 >> (index % 8)));
}
void header(std::vector<uint8_t>& flash, uint32_t offset, uint8_t partition) {
    std::fill_n(flash.begin() + offset, kBlock, uint8_t(0xff));
    std::memcpy(&flash[offset], "KATANA_FLASH____", 16);
    flash[offset + 16] = partition;
    flash[offset + 17] = 0;
}
// Appends a logical block in the first free physical block of a partition.
void appendBlock(std::vector<uint8_t>& flash, uint32_t offset, uint32_t size, uint16_t id, const uint8_t* data) {
    const int blocks = userBlocks(size);
    const uint32_t bitmapAt = offset + uint32_t(blocks + 1) * kBlock;
    for (int phys = 1; phys <= blocks && phys <= int(kBlock * 8); ++phys) {
        if (allocated(&flash[bitmapAt], phys)) continue;
        uint8_t* b = &flash[offset + uint32_t(phys) * kBlock];
        std::memcpy(b, data, kBlock);
        b[0] = uint8_t(id); b[1] = uint8_t(id >> 8);
        const uint16_t c = crc(b);
        b[62] = uint8_t(c); b[63] = uint8_t(c >> 8);
        const int index = phys - 1;
        flash[bitmapAt + uint32_t(index / 8)] &= uint8_t(~(0x80 >> (index % 8)));
        return;
    }
    throw std::runtime_error("flash partition full");
}
}

void stampSettings(std::vector<uint8_t>& flash, uint32_t rtcSeconds) {
    std::array<uint8_t, 64> block;
    if (!readFlashBlock(flash, kUser, kUserSize, 5, block)) {
        block.fill(0xff);
        block[6] = 0; block[7] = 0; block[8] = 0; block[9] = 1;
    }
    block[2] = uint8_t(rtcSeconds); block[3] = uint8_t(rtcSeconds >> 8);
    block[4] = uint8_t(rtcSeconds >> 16); block[5] = uint8_t(rtcSeconds >> 24);
    // Rewrite the latest copy in place, or append a new block.
    const int blocks = userBlocks(kUserSize);
    const uint32_t bitmapAt = kUser + uint32_t(blocks + 1) * kBlock;
    int latest = 0;
    for (int phys = 1; phys <= blocks; ++phys) {
        if (!allocated(&flash[bitmapAt + uint32_t((phys - 1) / int(kBlock * 8)) * kBlock], phys)) break;
        const uint8_t* b = &flash[kUser + uint32_t(phys) * kBlock];
        if ((b[0] | b[1] << 8) == 5 && (b[62] | b[63] << 8) == crc(b)) latest = phys;
    }
    if (!latest) { appendBlock(flash, kUser, kUserSize, 5, block.data()); return; }
    uint8_t* b = &flash[kUser + uint32_t(latest) * kBlock];
    std::copy(block.begin(), block.end(), b);
    const uint16_t c = crc(b);
    b[62] = uint8_t(c); b[63] = uint8_t(c >> 8);
}

std::vector<uint8_t> makeDefaultFlash(uint32_t rtcSeconds, uint64_t consoleId) {
    std::vector<uint8_t> flash(128 * 1024, 0xff);
    // Factory partition: region USA ('1'), English ('1'), NTSC ('0').
    for (uint32_t at : {kFactory, kFactory + 0xa0u}) std::memcpy(&flash[at], "00110Dreamcast  ", 16);
    for (int i = 0; i < 8; ++i) flash[kFactory + 0x56 + uint32_t(i)] = uint8_t(consoleId >> (8 * i));
    header(flash, kUser, 2);
    header(flash, kGame, 3);
    header(flash, kUnknown, 4);
    std::array<uint8_t, 64> syscfg;
    syscfg.fill(0xff);
    syscfg[2] = uint8_t(rtcSeconds); syscfg[3] = uint8_t(rtcSeconds >> 8);
    syscfg[4] = uint8_t(rtcSeconds >> 16); syscfg[5] = uint8_t(rtcSeconds >> 24);
    syscfg[6] = 0; // time zone
    syscfg[7] = 1; // English
    syscfg[8] = 0; // stereo
    syscfg[9] = 1; // automatic start
    appendBlock(flash, kUser, kUserSize, 5, syscfg.data());
    return flash;
}

bool readFlashBlock(const std::vector<uint8_t>& flash, uint32_t offset, uint32_t size, uint16_t id,
                    std::array<uint8_t, 64>& out) {
    if (std::memcmp(&flash[offset], "KATANA_FLASH____", 16) != 0) return false;
    const int blocks = userBlocks(size);
    const uint32_t bitmapAt = offset + uint32_t(blocks + 1) * kBlock;
    bool found = false;
    for (int phys = 1; phys <= blocks; ++phys) {
        if (!allocated(&flash[bitmapAt + uint32_t((phys - 1) / int(kBlock * 8)) * kBlock], phys)) break;
        const uint8_t* b = &flash[offset + uint32_t(phys) * kBlock];
        if ((b[0] | b[1] << 8) == id && (b[62] | b[63] << 8) == crc(b)) {
            std::copy_n(b, 64, out.begin());
            found = true;
        }
    }
    return found;
}

DiscBoot readDiscBoot(BootFirmware& fw) {
    DiscBoot out;
    const uint32_t base = fw.highDensityFad();
    out.ipBin.resize(2048 * 16);
    fw.readData(base, 16, out.ipBin.data());
    out.bootName.assign(reinterpret_cast<const char*>(&out.ipBin[0x60]), 16);
    out.bootName.erase(out.bootName.find_last_not_of(' ') + 1);
    std::vector<uint8_t> pvd(2048);
    fw.readData(base + 16, 1, pvd.data());
    if (std::memcmp(&pvd[1], "CD001", 5) != 0) throw std::runtime_error("no ISO 9660 volume on the disc");
    auto le32 = [](const uint8_t* p) { return uint32_t(p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24); };
    const uint32_t rootLba = le32(&pvd[156 + 2]), rootSize = le32(&pvd[156 + 10]);
    std::vector<uint8_t> dir((rootSize + 2047) / 2048 * 2048);
    fw.readData(rootLba + 150, uint32_t(dir.size() / 2048), dir.data());
    auto upper = [](std::string t) { for (auto& c : t) c = char(std::toupper(static_cast<unsigned char>(c))); return t; };
    uint32_t fileLba = 0, fileSize = 0;
    for (size_t at = 0; at < rootSize;) {
        const uint8_t len = dir[at];
        if (!len) { at = (at / 2048 + 1) * 2048; continue; }
        std::string name(reinterpret_cast<const char*>(&dir[at + 33]), dir[at + 32]);
        if (auto semi = name.find(';'); semi != std::string::npos) name.resize(semi);
        if (!(dir[at + 25] & 2) && upper(name) == upper(out.bootName)) {
            fileLba = le32(&dir[at + 2]);
            fileSize = le32(&dir[at + 10]);
            break;
        }
        at += len;
    }
    if (!fileSize) throw std::runtime_error("boot file not found: " + out.bootName);
    out.bootFile.resize((fileSize + 2047) / 2048 * 2048);
    fw.readData(fileLba + 150, uint32_t(out.bootFile.size() / 2048), out.bootFile.data());
    out.bootFile.resize(fileSize);
    return out;
}

void prepareDiscBoot(boot::BootBus& bus, BootFirmware& fw, hh::sh4::Sh4State& s, boot::SoundCpu& sound) {
    const auto flash = fw.flash();
    if (flash.size() != 128 * 1024) throw std::runtime_error("disc boot requires a flash image");
    std::fill(bus.ram.begin(), bus.ram.end(), uint8_t(0));
    std::fill_n(bus.ram.begin(), 64 * 1024, uint8_t(0xff));
    // Firmware vectors and the hook words the firmware calls are recognised at.
    const std::pair<uint32_t, uint32_t> vectors[] = {
        {0x8c0000b0, 0x8c001000}, {0x8c0000b4, 0x8c001002}, {0x8c0000b8, 0x8c001004},
        {0x8c0000bc, 0x8c001006}, {0x8c0000c0, 0x8c0010f0}, {0x8c0000e0, 0x8c001008}};
    for (const auto& [vector, hook] : vectors) {
        bus.write32(vector, hook);
        bus.write16(hook, uint16_t(kFirmwareOpcode));
    }
    bus.write32(0xa0800000, 0xeafffffe); // sound CPU: branch to itself

    // IP.BIN, then the boot file named in it, from the high-density area.
    const DiscBoot boot = readDiscBoot(fw);
    std::copy(boot.ipBin.begin(), boot.ipBin.end(), bus.ram.begin() + 0x8000);
    if (boot.bootFile.size() > bus.ram.size() - 0x10000) throw std::runtime_error("boot file too large");
    std::copy(boot.bootFile.begin(), boot.bootFile.end(), bus.ram.begin() + 0x10000);
    fw.setBootSectors(uint32_t(boot.bootFile.size() / 2048));

    // System information: id, factory properties and the clock of the system settings.
    uint8_t info[24] = {};
    std::copy_n(&flash[0x1a056], 8, info);
    std::copy_n(&flash[0x1a000], 5, info + 8);
    // The firmware stamps the system settings with the current clock at power-on.
    std::vector<uint8_t> updated = flash;
    stampSettings(updated, bus.clockSeconds());
    fw.setFlash(updated);
    std::array<uint8_t, 64> syscfg;
    if (readFlashBlock(updated, kUser, kUserSize, 5, syscfg)) std::copy_n(&syscfg[2], 8, info + 16);
    std::copy(info, info + 24, bus.ram.begin() + 0x68);

    // Checksum words some titles verify in the system area (reference firmware behaviour).
    uint32_t p = 0x8c0010f0;
    int sum = int(0xfff937d1);
    auto next = [&]() { const int16_t v = int16_t(bus.read16(p)); p += 2; return int(v); };
    for (int i = 0; i < 10; ++i) sum -= next();
    p += 2 * (0xee - 1);
    for (int i = 0; i < 3; ++i) sum += next();
    p += 2 * (0x347 - 1);
    for (int i = 0; i < 11; ++i) sum -= next();
    p += 2 * (0xbf8 - 1);
    for (int i = 0; i < 98; ++i) {
        const int16_t v = int16_t(sum < 0 ? std::min(-sum, 32767) : std::max(-sum, -32768));
        bus.write16(p, uint16_t(v));
        sum += next();
    }

    sound.writeRegister(0x289c, 2, 0x48);
    sound.writeRegister(0x28a8, 1, 0x18);
    sound.writeRegister(0x28ac, 1, 0x50);
    sound.writeRegister(0x28b0, 1, 0x08);
    bus.write32(0xffa00040, 0x8201);
    bus.write32(0xff80002c, 0x000a03f0);

    s.reset(0xac008300);
    s.r[15] = 0x8d000000;
    s.gbr = 0x8c000000;
    s.ssr = 0x40000001;
    s.spc = 0x8c000776;
    s.sgr = 0x8d000000;
    s.dbr = 0x8c000010;
    s.vbr = 0x8c000000;
    s.pr = 0xac00043c;
    s.fpul = 0;
    s.set_sr(0x400000f1);
    s.set_fpscr(0x00040001);
}

} // namespace ib::legacy
