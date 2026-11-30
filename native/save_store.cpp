// SPDX-License-Identifier: MIT
#include "ib/save_store.hpp"

#include "ib/save_file.hpp"

#include <array>
#include <cstring>
#include <fstream>

namespace ib::native {
namespace {
constexpr char kMagic[8] = {'I', 'B', 'S', 'A', 'V', 'E', '0', '1'};
constexpr size_t kHeader = 8 + 4 * 4; // magic, version, kind, size, crc

bool readFile(const std::filesystem::path& path, std::vector<uint8_t>& out) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return false;
    out.resize(size_t(in.tellg()));
    in.seekg(0);
    return bool(in.read(reinterpret_cast<char*>(out.data()), std::streamsize(out.size())));
}
void put32(std::vector<uint8_t>& v, uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back(uint8_t(x >> (8 * i))); }
uint32_t get32(const uint8_t* p) { return uint32_t(p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24); }
}

uint32_t crc32(std::span<const uint8_t> data) {
    static const auto table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    uint32_t c = 0xffffffffu;
    for (uint8_t b : data) c = table[(c ^ b) & 0xff] ^ (c >> 8);
    return ~c;
}

SaveStore::SaveStore(std::filesystem::path dir, std::string name, uint32_t kind, size_t size)
    : dir_(std::move(dir)), name_(std::move(name)), kind_(kind), size_(size) {}

std::vector<uint8_t> SaveStore::encode(std::span<const uint8_t> data) const {
    std::vector<uint8_t> out(kMagic, kMagic + 8);
    put32(out, kVersion);
    put32(out, kind_);
    put32(out, uint32_t(data.size()));
    put32(out, crc32(data));
    out.insert(out.end(), data.begin(), data.end());
    return out;
}

bool SaveStore::decode(std::span<const uint8_t> file, std::vector<uint8_t>& data, std::string& why) const {
    if (file.size() < kHeader || std::memcmp(file.data(), kMagic, 8) != 0) { why = "not a save container"; return false; }
    const uint32_t version = get32(&file[8]), kind = get32(&file[12]), size = get32(&file[16]), crc = get32(&file[20]);
    if (version != kVersion) { why = "unsupported version " + std::to_string(version); return false; }
    if (kind != kind_) { why = "different save kind"; return false; }
    if (size != size_ || file.size() != kHeader + size) { why = "truncated or wrong size"; return false; }
    const auto payload = file.subspan(kHeader);
    if (crc32(payload) != crc) { why = "CRC mismatch"; return false; }
    data.assign(payload.begin(), payload.end());
    return true;
}

SaveStore::Loaded SaveStore::load() {
    Loaded out;
    std::vector<uint8_t> raw;
    std::string why;
    if (readFile(current(), raw)) {
        if (decode(raw, out.data, why)) { out.source = Source::Current; return out; }
        out.note = current().filename().string() + ": " + why;
    }
    if (readFile(backup(), raw)) {
        std::string backupWhy;
        if (decode(raw, out.data, backupWhy)) { out.source = Source::Backup; return out; }
        out.note += (out.note.empty() ? "" : "; ") + backup().filename().string() + ": " + backupWhy;
    }
    if (readFile(legacy(), raw) && raw.size() == size_) {
        // Version 0: a raw image. Store it as a container; the original stays untouched.
        out.data = raw;
        out.source = Source::Migrated;
        if (const auto ec = replaceSaveFile(current(), std::as_bytes(std::span<const uint8_t>(encode(raw)))))
            out.note += (out.note.empty() ? "" : "; ") + std::string("migration not written: ") + ec.message();
        return out;
    }
    out.data.clear();
    out.source = Source::Fresh;
    return out;
}

std::error_code SaveStore::save(std::span<const uint8_t> data) {
    if (data.size() != size_) return std::make_error_code(std::errc::invalid_argument);
    std::error_code ec;
    std::filesystem::create_directories(dir_, ec);
    if (ec) return ec;
    // Keep the current generation as the backup when it is valid.
    std::vector<uint8_t> raw, decoded;
    std::string why;
    if (readFile(current(), raw) && decode(raw, decoded, why)) {
        if (const auto backupError = replaceSaveFile(backup(), std::as_bytes(std::span<const uint8_t>(raw)))) return backupError;
    }
    const auto encoded = encode(data);
    return replaceSaveFile(current(), std::as_bytes(std::span<const uint8_t>(encoded)));
}

} // namespace ib::native
