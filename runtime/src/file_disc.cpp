// SPDX-License-Identifier: MIT
#include "ib/port/file_disc.hpp"

#include "ib/local_file.hpp"
#include "ib/save_store.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace ib::port {
namespace {
constexpr uint32_t kSector = 2048;
constexpr uint32_t kReadAhead = 32 * kSector;
constexpr char kMagic[8] = {'I', 'B', 'D', 'I', 'S', 'C', '0', '1'};

uint32_t sectorsOf(uint64_t bytes) { return uint32_t((bytes + kSector - 1) / kSector); }
uint32_t le32(const uint8_t* p) { return uint32_t(p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24); }

std::array<uint8_t, 2048> readOne(DiscSource& disc, uint32_t fad) {
    std::array<uint8_t, 2048> s;
    if (disc.read(fad, 1, s).status != ReadStatus::Ok) throw std::runtime_error("cannot read disc sector " + std::to_string(fad));
    return s;
}

bool safeRelative(const std::string& path) {
    if (path.empty() || path.front() == '/' || path.find('\\') != std::string::npos || path.find(':') != std::string::npos)
        return false;
    size_t start = 0;
    while (start <= path.size()) {
        const size_t end = path.find('/', start);
        const std::string part = path.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (part.empty() || part == "." || part == "..") return false;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return true;
}

void walk(DiscSource& disc, DiscIndex& index, uint32_t lba, uint32_t size, const std::string& prefix, int depth) {
    if (depth > 16) throw std::runtime_error("ISO 9660 directory tree too deep");
    const uint32_t sectors = (size + kSector - 1) / kSector;
    std::vector<uint8_t> dir(size_t(sectors) * kSector);
    for (uint32_t i = 0; i < sectors; ++i) {
        const auto s = readOne(disc, lba + 150 + i);
        index.metadata[lba + 150 + i] = s;
        std::copy(s.begin(), s.end(), dir.begin() + size_t(i) * kSector);
    }
    for (size_t at = 0; at < size;) {
        const uint8_t len = dir[at];
        if (!len) { at = (at / kSector + 1) * kSector; continue; }
        if (at + len > dir.size() || len < 34) throw std::runtime_error("invalid ISO 9660 directory record");
        const uint8_t nameLength = dir[at + 32];
        const uint8_t* name = &dir[at + 33];
        const bool self = nameLength == 1 && (name[0] == 0 || name[0] == 1);
        if (!self) {
            std::string n(reinterpret_cast<const char*>(name), nameLength);
            if (auto semi = n.find(';'); semi != std::string::npos) n.resize(semi);
            if (!n.empty() && n.back() == '.') n.pop_back();
            const uint32_t extent = le32(&dir[at + 2]), length = le32(&dir[at + 10]);
            const std::string path = prefix.empty() ? n : prefix + "/" + n;
            if (!safeRelative(path)) throw std::runtime_error("unsafe path on the disc: " + path);
            if (dir[at + 25] & 2) walk(disc, index, extent, length, path, depth + 1);
            else index.files.push_back({path, extent + 150, length});
        }
        at += len;
    }
}

// The directory records of the files that changed, in the directory at `lba` and the ones below it.
void patchDirectory(DiscIndex& index, const std::map<std::string, DiscFile>& changed, uint32_t lba, uint32_t size, const std::string& prefix, int depth) {
    if (depth > 16) throw std::runtime_error("ISO 9660 directory tree too deep");
    for (uint32_t i = 0; i < sectorsOf(size); ++i) {
        const auto found = index.metadata.find(lba + 150 + i);
        if (found == index.metadata.end()) throw std::runtime_error("the disc index has no directory " + prefix);
        auto& dir = found->second; // a record never crosses two sectors
        for (size_t at = 0; at + 34 <= kSector && dir[at];) {
            const size_t len = dir[at], nameLength = dir[at + 32];
            if (len < 34 || at + len > kSector || 33 + nameLength > len) throw std::runtime_error("invalid ISO 9660 directory record");
            uint8_t* const record = &dir[at];
            at += len;
            if (nameLength == 1 && record[33] < 2) continue;
            std::string n(reinterpret_cast<const char*>(record + 33), nameLength);
            if (auto semi = n.find(';'); semi != std::string::npos) n.resize(semi);
            if (!n.empty() && n.back() == '.') n.pop_back();
            const std::string path = prefix.empty() ? n : prefix + "/" + n;
            if (record[25] & 2) { patchDirectory(index, changed, le32(record + 2), le32(record + 10), path, depth + 1); continue; }
            const auto file = changed.find(path);
            if (file == changed.end()) continue;
            const auto both = [](uint8_t* p, uint32_t v) { // little-endian, then big-endian
                for (int b = 0; b < 4; ++b) p[b] = p[7 - b] = uint8_t(v >> (8 * b));
            };
            both(record + 2, file->second.fad - 150);
            both(record + 10, file->second.size);
        }
    }
}

template <typename T> void put(std::ofstream& out, T v) { out.write(reinterpret_cast<const char*>(&v), sizeof v); }
template <typename T> T get(std::ifstream& in) {
    T v{};
    if (!in.read(reinterpret_cast<char*>(&v), sizeof v)) throw std::runtime_error("truncated disc index");
    return v;
}
}

DiscIndex scanDisc(DiscSource& disc) {
    DiscIndex index;
    index.tracks = disc.tracks();
    uint32_t base = 0;
    for (const auto& t : index.tracks) {
        if (t.data && t.fad < 45150)
            for (uint32_t i = 0; i < t.length; ++i) index.metadata[t.fad + i] = readOne(disc, t.fad + i);
        if (t.data && t.fad >= 45150 && !base) base = t.fad;
    }
    if (!base) throw std::runtime_error("no high-density data track");
    for (uint32_t i = 0; i < 16; ++i) index.metadata[base + i] = readOne(disc, base + i);
    std::array<uint8_t, 2048> pvd{};
    bool havePvd = false;
    for (uint32_t i = 16; i < 64; ++i) {
        const auto s = readOne(disc, base + i);
        index.metadata[base + i] = s;
        if (std::memcmp(&s[1], "CD001", 5) != 0) throw std::runtime_error("invalid ISO 9660 volume descriptor");
        if (s[0] == 1 && !havePvd) { pvd = s; havePvd = true; }
        if (s[0] == 255) break;
    }
    if (!havePvd) throw std::runtime_error("no ISO 9660 primary volume descriptor");
    const uint32_t tableSize = le32(&pvd[132]);
    auto be32 = [](const uint8_t* p) { return uint32_t(p[3] | p[2] << 8 | p[1] << 16 | uint32_t(p[0]) << 24); };
    for (uint32_t table : {le32(&pvd[140]), le32(&pvd[144]), be32(&pvd[148]), be32(&pvd[152])}) {
        if (!table) continue;
        for (uint32_t i = 0; i < (tableSize + kSector - 1) / kSector; ++i)
            index.metadata[table + 150 + i] = readOne(disc, table + 150 + i);
    }
    walk(disc, index, le32(&pvd[156 + 2]), le32(&pvd[156 + 10]), "", 0);
    std::sort(index.files.begin(), index.files.end(), [](const DiscFile& a, const DiscFile& b) { return a.fad < b.fad; });
    return index;
}

void extractFiles(DiscSource& disc, const DiscIndex& index, const std::filesystem::path& root) {
    std::vector<uint8_t> buffer(64 * kSector);
    for (const auto& f : index.files) {
        const auto target = root / std::filesystem::u8path(f.path);
        std::filesystem::create_directories(target.parent_path());
        std::ofstream out(target, std::ios::binary | std::ios::trunc);
        if (!out) throw std::runtime_error("cannot create " + target.string());
        uint32_t left = f.size, fad = f.fad;
        while (left) {
            const uint32_t sectors = std::min<uint32_t>(64, (left + kSector - 1) / kSector);
            const auto r = disc.read(fad, sectors, buffer);
            if (r.status != ReadStatus::Ok) throw std::runtime_error("cannot read " + f.path + " from the disc");
            const uint32_t bytes = std::min<uint32_t>(left, sectors * kSector);
            out.write(reinterpret_cast<const char*>(buffer.data()), bytes);
            left -= bytes;
            fad += sectors;
        }
        out.close();
        if (!out) throw std::runtime_error("cannot write " + target.string());
    }
}

void saveIndex(const DiscIndex& index, const std::filesystem::path& path) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(kMagic, sizeof kMagic);
    put<uint32_t>(out, uint32_t(index.tracks.size()));
    for (const auto& t : index.tracks) { put(out, t.number); put(out, t.fad); put(out, t.length); put<uint8_t>(out, t.data); }
    put<uint32_t>(out, uint32_t(index.files.size()));
    for (const auto& f : index.files) {
        put(out, f.fad); put(out, f.size); put<uint16_t>(out, uint16_t(f.path.size()));
        out.write(f.path.data(), std::streamsize(f.path.size()));
    }
    put<uint32_t>(out, uint32_t(index.metadata.size()));
    for (const auto& [fad, sector] : index.metadata) {
        put(out, fad);
        out.write(reinterpret_cast<const char*>(sector.data()), kSector);
    }
    out.close();
    if (!out) throw std::runtime_error("cannot write the disc index");
}

DiscIndex loadIndex(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    char magic[8];
    if (!in.read(magic, 8) || std::memcmp(magic, kMagic, 8) != 0) throw std::runtime_error("not a disc index: " + path.string());
    DiscIndex index;
    for (uint32_t n = get<uint32_t>(in); n; --n) {
        DiscTrack t;
        t.number = get<uint32_t>(in); t.fad = get<uint32_t>(in); t.length = get<uint32_t>(in); t.data = get<uint8_t>(in);
        index.tracks.push_back(t);
    }
    for (uint32_t n = get<uint32_t>(in); n; --n) {
        DiscFile f;
        f.fad = get<uint32_t>(in); f.size = get<uint32_t>(in);
        f.path.resize(get<uint16_t>(in));
        if (!in.read(f.path.data(), std::streamsize(f.path.size())) || !safeRelative(f.path))
            throw std::runtime_error("invalid path in the disc index");
        index.files.push_back(std::move(f));
    }
    for (uint32_t n = get<uint32_t>(in); n; --n) {
        const uint32_t fad = get<uint32_t>(in);
        auto& sector = index.metadata[fad];
        if (!in.read(reinterpret_cast<char*>(sector.data()), kSector)) throw std::runtime_error("truncated disc index");
    }
    std::sort(index.files.begin(), index.files.end(), [](const DiscFile& a, const DiscFile& b) { return a.fad < b.fad; });
    return index;
}

FileTreeDisc::FileTreeDisc(std::filesystem::path root, DiscIndex index) : root_(std::move(root)), index_(std::move(index)) {}

void FileTreeDisc::replace(std::map<std::string, std::vector<uint8_t>> files) {
    if (files.empty()) return;
    DiscIndex index = index_;
    const auto game = std::find_if(index.tracks.begin(), index.tracks.end(), [](const DiscTrack& t) { return t.data && t.fad >= 45150; });
    if (game == index.tracks.end()) throw std::runtime_error("no high-density data track");
    // The largest space between two things of the disc.
    uint32_t space = game->fad, end = space, used = space;
    const auto taken = [&](uint32_t from, uint32_t count) {
        if (from > used && from - used > end - space) { space = used; end = from; }
        used = std::max(used, from + count);
    };
    auto sector = index.metadata.lower_bound(game->fad);
    for (const auto& f : index.files) {
        for (; sector != index.metadata.end() && sector->first < f.fad; ++sector) taken(sector->first, 1);
        if (f.fad >= game->fad) taken(f.fad, sectorsOf(f.size));
    }
    for (; sector != index.metadata.end(); ++sector) taken(sector->first, 1);
    taken(game->fad + game->length, 0);
    std::map<std::string, DiscFile> changed;
    for (const auto& [path, bytes] : files) {
        const auto file = std::find_if(index.files.begin(), index.files.end(), [&](const DiscFile& f) { return f.path == path; });
        if (file == index.files.end()) throw std::runtime_error("not on the disc: " + path);
        if (sectorsOf(bytes.size()) > sectorsOf(file->size)) {
            if (sectorsOf(bytes.size()) > end - space) throw std::runtime_error("no space on the disc for " + path);
            file->fad = space;
            space += sectorsOf(bytes.size());
        }
        file->size = uint32_t(bytes.size());
        changed[path] = *file;
    }
    std::sort(index.files.begin(), index.files.end(), [](const DiscFile& a, const DiscFile& b) { return a.fad < b.fad; });
    // The volume descriptor names the root directory.
    uint32_t root = 0, rootSize = 0;
    for (uint32_t i = 16; i < 64 && !root; ++i)
        if (const auto s = index.metadata.find(game->fad + i); s != index.metadata.end() && s->second[0] == 1 && !std::memcmp(&s->second[1], "CD001", 5)) {
            root = le32(&s->second[156 + 2]);
            rootSize = le32(&s->second[156 + 10]);
        }
    if (!root) throw std::runtime_error("no ISO 9660 primary volume descriptor");
    patchDirectory(index, changed, root, rootSize, "", 0);
    index_ = std::move(index);
    for (auto& [path, bytes] : files) replaced_[path] = std::move(bytes);
    ahead_.clear();
    aheadFile_ = 0;
}

uint32_t FileTreeDisc::replacedIdentity() const {
    if (replaced_.empty()) return 0;
    std::vector<uint8_t> all;
    for (const auto& [path, bytes] : replaced_) {
        all.insert(all.end(), path.begin(), path.end());
        for (int b = 0; b < 5; ++b) all.push_back(b ? uint8_t(bytes.size() >> (8 * (b - 1))) : 0);
        all.insert(all.end(), bytes.begin(), bytes.end());
    }
    return native::crc32(all);
}

bool FileTreeDisc::readSector(uint32_t fad, uint8_t* out) {
    if (auto m = index_.metadata.find(fad); m != index_.metadata.end()) {
        std::copy(m->second.begin(), m->second.end(), out);
        return true;
    }
    auto it = std::upper_bound(index_.files.begin(), index_.files.end(), fad,
                               [](uint32_t f, const DiscFile& file) { return f < file.fad; });
    if (it != index_.files.begin()) {
        const auto& file = *std::prev(it);
        const uint32_t sectors = (file.size + kSector - 1) / kSector;
        if (fad - file.fad < sectors) {
            const uint64_t offset = uint64_t(fad - file.fad) * kSector;
            const size_t want = size_t(std::min<uint64_t>(kSector, file.size - offset));
            if (const auto other = replaced_.find(file.path); other != replaced_.end()) {
                std::copy_n(other->second.begin() + ptrdiff_t(offset), want, out);
                std::fill(out + want, out + kSector, uint8_t(0));
                return true;
            }
            if (aheadFile_ != file.fad || offset != aheadNext_ || offset + want > aheadOffset_ + ahead_.size()) {
                ahead_.resize(size_t(std::min<uint64_t>(kReadAhead, file.size - offset)));
                const auto r = native::readLocalFile(root_ / std::filesystem::u8path(file.path), offset,
                                                     std::as_writable_bytes(std::span(ahead_)));
                if (r.status == native::ReadStatus::not_found) ++missing_;
                const bool read = r.status == native::ReadStatus::complete || r.status == native::ReadStatus::end_of_file;
                ahead_.resize(read ? std::min(ahead_.size(), size_t(r.bytesRead)) : 0);
                aheadFile_ = file.fad;
                aheadOffset_ = offset;
                if (ahead_.size() < want) return false;
            }
            std::copy_n(ahead_.begin() + ptrdiff_t(offset - aheadOffset_), want, out);
            aheadNext_ = offset + kSector;
            std::fill(out + want, out + kSector, uint8_t(0));
            return true;
        }
    }
    std::fill(out, out + kSector, uint8_t(0)); // sector of a data track outside every file
    return true;
}

SectorRead FileTreeDisc::read(uint32_t fad, uint32_t count, std::span<uint8_t> out) {
    SectorRead r;
    if (out.size() < size_t(count) * kSector) { r.status = ReadStatus::Failed; return r; }
    for (uint32_t i = 0; i < count; ++i, ++fad) {
        const bool inData = std::any_of(index_.tracks.begin(), index_.tracks.end(), [&](const DiscTrack& t) {
            return t.data && fad >= t.fad && fad - t.fad < t.length;
        });
        if (!inData) { r.status = ReadStatus::OutOfRange; return r; }
        if (!readSector(fad, out.data() + size_t(i) * kSector)) { r.status = ReadStatus::Failed; return r; }
        ++r.sectors;
    }
    return r;
}

} // namespace ib::port
