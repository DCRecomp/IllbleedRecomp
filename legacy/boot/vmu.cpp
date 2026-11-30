// SPDX-License-Identifier: MIT
#include "vmu.hpp"

#include <algorithm>
#include <chrono>
#include <string_view>

namespace ib::boot {
namespace {
constexpr uint32_t kStorage = 0x02000000, kLcd = 0x04000000, kClock = 0x08000000;
constexpr uint32_t kDeviceStatus = 5, kDeviceStatusAll = 6, kReply = 7, kData = 8;
constexpr uint32_t kUnknownFunction = 0xfe, kUnknownCommand = 0xfd, kTransmitAgain = 0xfc, kFileError = 0xfb;

uint32_t swap32(uint32_t v) { return (v >> 24) | ((v >> 8) & 0xff00) | ((v << 8) & 0xff0000) | (v << 24); }
void put16(std::vector<uint8_t>& f, size_t at, uint16_t v) { f[at] = uint8_t(v); f[at + 1] = uint8_t(v >> 8); }
}

std::vector<uint8_t> VmuDevice::blank() {
    std::vector<uint8_t> f(kSize, 0);
    const size_t root = 255 * 512, fat = 254 * 512;
    std::fill_n(f.begin() + root, 16, uint8_t(0x55)); // formatted marker
    // Time stamp of the format (BCD century, year, month, day, hour, minute, second, weekday).
    const uint8_t stamp[8] = {0x19, 0x99, 0x09, 0x09, 0x00, 0x00, 0x00, 0x03};
    std::copy(std::begin(stamp), std::end(stamp), f.begin() + root + 0x30);
    const uint16_t media[] = {0xff, 0, 0xff, 0xfe, 1, 0xfd, 0xd};
    for (size_t i = 0; i < std::size(media); ++i) put16(f, root + 0x40 + 2 * i, media[i]);
    put16(f, root + 0x50, 0xc8); // user blocks
    put16(f, root + 0x52, 0x1f);
    for (int b = 0; b < 256; ++b) put16(f, fat + 2 * size_t(b), 0xfffc); // free
    put16(f, fat + 2 * 255, 0xfffa);
    put16(f, fat + 2 * 254, 0xfffa);
    for (int b = 253; b > 241; --b) put16(f, fat + 2 * size_t(b), uint16_t(b - 1));
    put16(f, fat + 2 * 241, 0xfffa);
    return f;
}

std::vector<uint32_t> VmuDevice::reply(const uint32_t* in, uint32_t words, uint32_t clockSeconds) {
    std::vector<uint8_t> out;
    auto w8 = [&](uint8_t v) { out.push_back(v); };
    auto w16 = [&](uint16_t v) { w8(uint8_t(v)); w8(uint8_t(v >> 8)); };
    auto w32 = [&](uint32_t v) { w16(uint16_t(v)); w16(uint16_t(v >> 16)); };
    auto text = [&](std::string_view s, size_t n) { for (size_t i = 0; i < n; ++i) w8(i < s.size() ? uint8_t(s[i]) : uint8_t(' ')); };
    const uint32_t header = in[0], command = header & 0xff, send = (header >> 16) & 0xff, reci = (header >> 8) & 0xff;
    const uint32_t args = words - 1;
    auto arg = [&](uint32_t i) { return i < args ? in[1 + i] : 0u; };
    uint32_t response = kUnknownCommand;
    switch (command) {
    case 1: case 2:
        w32(kStorage | kLcd | kClock);
        w32(0x403f7e7e); w32(0x00100500); w32(0x00410f00);
        w8(0xff); w8(0);
        text("Visual Memory", 30);
        text("Produced By or Under License From SEGA ENTERPRISES,LTD.", 60);
        w16(0x007c); w16(0x0082);
        if (command == 2) text("Version 1.005,1999/04/15,315-6208-03,SEGA Visual Memory System BIOS Produced by ", 80);
        response = command == 1 ? kDeviceStatus : kDeviceStatusAll;
        break;
    case 0x0a: // GetMediaInfo
        if (arg(0) == kStorage) {
            w32(kStorage);
            for (int i = 0; i < 24; ++i) w8(flash[255 * 512 + 0x40 + size_t(i)]);
            response = kData;
        } else if (arg(0) == kLcd && arg(1) == 0) {
            w32(kLcd); w8(47); w8(31); w8(0x10); w8(2);
            response = kData;
        } else response = kUnknownFunction;
        break;
    case 0x0b: // BlockRead
        if (arg(0) == kStorage) {
            const uint32_t block = swap32(arg(1)) & 0xffff;
            ++blockReads;
            w32(kStorage); w32(arg(1));
            for (int i = 0; i < 512; ++i) w8(flash[(block & 255) * 512 + size_t(i)]);
            response = kData;
        } else if (arg(0) == kClock) {
            if (arg(1) != 0) { response = kTransmitAgain; break; }
            const auto days = std::chrono::sys_days{std::chrono::year{1950} / 1 / 1} + std::chrono::days{clockSeconds / 86400};
            const std::chrono::year_month_day ymd{days};
            const uint32_t s = clockSeconds % 86400;
            const int year = int(ymd.year());
            w32(kClock);
            w8(uint8_t(year % 256)); w8(uint8_t(year / 256)); w8(uint8_t(unsigned(ymd.month())));
            w8(uint8_t(unsigned(ymd.day()))); w8(uint8_t(s / 3600)); w8(uint8_t(s / 60 % 60)); w8(uint8_t(s % 60)); w8(0);
            response = kData;
        } else response = kUnknownFunction;
        break;
    case 0x0c: // BlockWrite
        if (arg(0) == kStorage) {
            const uint32_t bph = swap32(arg(1)), block = bph & 0xffff, phase = (bph >> 16) & 0xff;
            const size_t at = size_t(block) * 512 + size_t(phase) * 128, length = size_t(args > 2 ? args - 2 : 0) * 4;
            if (at + length > kSize) { response = kFileError; break; }
            for (size_t i = 0; i < length; ++i) flash[at + i] = uint8_t(in[3 + i / 4] >> (8 * (i % 4)));
            ++blockWrites;
            dirty = true;
            response = kReply;
        } else if (arg(0) == kLcd || arg(0) == kClock) {
            response = kReply; // LCD image and clock setting have no effect on the game
        } else response = kUnknownFunction;
        break;
    case 0x0d: case 0x0e: // GetLastError, SetCondition
    case 3: case 4:       // reset, kill
        response = kReply;
        break;
    default:
        break;
    }
    while (out.size() % 4) out.push_back(0);
    std::vector<uint32_t> reply(1 + out.size() / 4);
    for (size_t i = 0; i < out.size(); i += 4)
        reply[1 + i / 4] = out[i] | out[i + 1] << 8 | out[i + 2] << 16 | uint32_t(out[i + 3]) << 24;
    reply[0] = response | send << 8 | reci << 16 | uint32_t(reply.size() - 1) << 24;
    return reply;
}

} // namespace ib::boot
