// SPDX-License-Identifier: MIT
// The watcher of a session (coverage.hpp): the only part that needs the machine and the compiled image.
#include "coverage.hpp"

#include "sh4/image.hpp"
#include "system/bus/services.hpp"
#include "system/machine/hybrid_machine.hpp"

#include <algorithm>
#include <cstring>
#include <tuple>

namespace ib::boot {
namespace {
constexpr uint32_t kImage = 0x8c010000;

uint32_t ram32(const HybridMachine& m, uint32_t address) {
    uint32_t v = 0;
    std::memcpy(&v, m.bus.ram.data() + (address & 0x00ffffff), 4);
    return v;
}
} // namespace

CoverageRecorder::CoverageRecorder(port::DiscSource& disc) : disc_(disc), index_(port::scanDisc(disc)), scenes_(SceneTable::kCount) {
    for (const auto& f : index_.files) {
        const uint32_t n = (f.size + 2047) / 2048;
        seen_.push_back({f.fad, n, std::vector<bool>(n), 0});
    }
    // The two endings, in English and in Japanese.
    for (const auto& [names, music, which] : {std::tuple{"STAFF_FE.DAT", "FORM033A.ADX", 'A'}, std::tuple{"STAFF_FJ.DAT", "FORM033A.ADX", 'A'},
                                              std::tuple{"STAFF_TE.DAT", "FORM033B.ADX", 'B'}, std::tuple{"STAFF_TJ.DAT", "FORM033B.ADX", 'B'}})
        if (const auto *a = find(names), *b = find(music); a && b) credits_.push_back({a, b, which});
}

const CoverageRecorder::Seen* CoverageRecorder::find(const std::string& name) const {
    for (size_t i = 0; i < index_.files.size(); ++i) {
        const auto& p = index_.files[i].path;
        if (p == name || (p.size() > name.size() && p.ends_with(name) && p[p.size() - name.size() - 1] == '/')) return &seen_[i];
    }
    return nullptr;
}

port::SectorRead CoverageRecorder::read(uint32_t fad, uint32_t count, std::span<uint8_t> out) {
    const auto result = disc_.read(fad, count, out);
    if (result.status != port::ReadStatus::Ok) return result;
    // The files are in the order of the disc and do not overlap.
    auto next = std::upper_bound(seen_.begin(), seen_.end(), fad, [](uint32_t at, const Seen& s) { return at < s.fad; });
    if (next != seen_.begin()) --next;
    for (; next != seen_.end() && next->fad < fad + count; ++next)
        for (uint32_t s = std::max(fad, next->fad); s < std::min(fad + count, next->fad + next->count); ++s)
            if (!next->read[s - next->fad]) { next->read[s - next->fad] = true; ++next->total; }
    return result;
}

void CoverageRecorder::attach(HybridMachine& m) { m.ran.assign(image::wordCount, 0); }

void CoverageRecorder::field(const HybridMachine& m) {
    ++fields_;
    const uint32_t scene = ram32(m, SceneTable::kIndex);
    if (scene < scenes_.size()) ++scenes_[scene];
    if (!end_.memory && scene == SceneTable::kCredits && m.bus.ram[SceneTable::kCreditsState & 0x00ffffff] == SceneTable::kCreditsOver)
        end_.memory = fields_;
    if (!end_.disc)
        for (const auto& c : credits_)
            if (c.names->total == c.names->count && uint64_t(c.music->total) * 100 >= uint64_t(c.music->count) * 95) {
                end_.disc = fields_;
                end_.which = c.which;
                break;
            }
}

Coverage CoverageRecorder::result(const HybridMachine& m) const {
    Coverage c;
    c.fields = fields_;
    c.end = end_;
    for (size_t i = 0; i < seen_.size(); ++i) {
        const auto& s = seen_[i];
        Coverage::File f;
        f.sectors = s.count;
        for (uint32_t k = 0; k < s.count; ++k) {
            if (!s.read[k]) continue;
            if (!f.read.empty() && f.read.back().second + 1 == k) f.read.back().second = k;
            else f.read.emplace_back(k, k);
        }
        c.files[index_.files[i].path] = std::move(f);
    }
    for (uint32_t at : findRoutines(image::words, image::wordCount, kImage)) {
        const uint32_t i = (at - kImage) / 2;
        c.routines[at] = i < m.ran.size() && m.ran[i];
    }
    // The names come from the boot file, not from the memory of the moment.
    auto byte = [&](uint32_t a) { const uint32_t i = a - kImage; return i / 2 < image::wordCount ? uint8_t(image::words[i / 2] >> (i & 1) * 8) : uint8_t(0); };
    for (uint32_t id = 0; id < SceneTable::kCount; ++id) {
        const uint32_t entry = SceneTable::kTable + id * SceneTable::kEntry;
        uint32_t name = 0;
        for (int b = 0; b < 4; ++b) name |= uint32_t(byte(entry + b)) << 8 * b;
        std::string text;
        for (uint8_t ch; text.size() < 16 && (ch = byte(name)) > ' ' && ch < 0x7f; ++name) text += char(ch);
        c.scenes[id] = {text.empty() ? "?" : text, scenes_[id]};
    }
    for (uint32_t id = uint32_t(Service::Timer); id <= uint32_t(Service::Cache); ++id) c.services[id] = m.bus.serviceHits[id];
    return c;
}

} // namespace ib::boot
