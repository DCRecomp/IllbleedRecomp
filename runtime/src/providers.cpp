// SPDX-License-Identifier: MIT
#include "ib/port/providers.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <fstream>
#include <system_error>

namespace ib::port {
namespace {
using clock = std::chrono::steady_clock;
uint64_t since(clock::time_point start) {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(clock::now() - start).count());
}
}

SectorRead MeteredDisc::read(uint32_t fad, uint32_t count, std::span<uint8_t> out) {
    const auto start = clock::now();
    const auto r = inner_.read(fad, count, out);
    stats_.nanoseconds += since(start);
    ++stats_.calls;
    stats_.units += r.sectors;
    if (r.status != ReadStatus::Ok) ++stats_.failures;
    return r;
}

SectorRead ShadowDisc::read(uint32_t fad, uint32_t count, std::span<uint8_t> out) {
    const auto start = clock::now();
    const auto first = primary_.read(fad, count, out);
    stats_.nanoseconds += since(start);
    scratch_.assign(out.size(), 0);
    const auto second = secondary_.read(fad, count, scratch_);
    ++stats_.calls;
    stats_.units += first.sectors;
    if (first.status != second.status || first.sectors != second.sectors) {
        ++stats_.mismatches;
        if (!firstMismatch_) firstMismatch_ = fad;
    } else {
        for (uint32_t i = 0; i < first.sectors; ++i) {
            if (std::memcmp(out.data() + size_t(i) * 2048, scratch_.data() + size_t(i) * 2048, 2048) != 0) {
                ++stats_.mismatches;
                if (!firstMismatch_) firstMismatch_ = fad + i;
            }
        }
    }
    if (first.status != ReadStatus::Ok) ++stats_.failures;
    return first;
}

PadState MeteredPad::poll(unsigned port) {
    const auto start = clock::now();
    const auto s = inner_.poll(port);
    stats_.nanoseconds += since(start);
    ++stats_.calls;
    if (!(s == last_)) ++stats_.units;
    last_ = s;
    return s;
}

void MeteredFrames::present(const FrameView& frame) {
    const auto start = clock::now();
    if (inner_) inner_->present(frame);
    stats_.nanoseconds += since(start);
    ++stats_.calls;
    if (!frame.rgba.empty()) ++stats_.units;
}

uint32_t HostClock::secondsSince1950() const {
    // 1950-01-01 to 1970-01-01: 7305 days.
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return uint32_t(std::chrono::duration_cast<std::chrono::seconds>(now).count() + 631152000);
}

std::optional<std::vector<uint8_t>> DirectoryStore::load(std::string_view name) {
    std::ifstream in(dir_ / std::string(name), std::ios::binary | std::ios::ate);
    if (!in) return std::nullopt;
    std::vector<uint8_t> data(size_t(in.tellg()));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(data.data()), std::streamsize(data.size()))) return std::nullopt;
    return data;
}

bool DirectoryStore::store(std::string_view name, std::span<const uint8_t> data) {
    std::error_code ec;
    std::filesystem::create_directories(dir_, ec);
    const auto target = dir_ / std::string(name);
    auto temporary = target;
    temporary += ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()))) return false;
        out.close();
        if (!out) return false;
    }
    std::filesystem::rename(temporary, target, ec);
    return !ec;
}

} // namespace ib::port
