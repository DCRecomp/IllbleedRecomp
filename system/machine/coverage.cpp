// SPDX-License-Identifier: MIT
#include "coverage.hpp"

#include "sh4/ops.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <optional>
#include <stdexcept>

namespace ib::boot {
namespace {
std::string number(uint64_t v) { return std::to_string(v); }
std::string address(uint32_t a) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", a);
    return text;
}

struct Reader {
    std::string_view rest;
    std::string_view line() {
        const size_t stop = rest.find('\n');
        if (stop == std::string_view::npos) throw std::runtime_error("a cobertura está cortada");
        const auto l = rest.substr(0, stop);
        rest.remove_prefix(stop + 1);
        return l;
    }
};
std::string_view word(std::string_view& l) {
    const size_t stop = std::min(l.find(' '), l.size());
    const auto w = l.substr(0, stop);
    l.remove_prefix(std::min(stop + 1, l.size()));
    return w;
}
uint64_t value(std::string_view w, int base = 10) {
    uint64_t v = 0;
    const auto [stop, error] = std::from_chars(w.data(), w.data() + w.size(), v, base);
    if (w.empty() || error != std::errc{} || stop != w.data() + w.size()) throw std::runtime_error("número inválido na cobertura");
    return v;
}
}

// ---- What was seen ----

uint32_t Coverage::File::seen() const {
    uint32_t n = 0;
    for (const auto& [first, last] : read) n += last - first + 1;
    return n;
}

void Coverage::File::add(const File& other) {
    sectors = std::max(sectors, other.sectors);
    read.insert(read.end(), other.read.begin(), other.read.end());
    std::sort(read.begin(), read.end());
    std::vector<std::pair<uint32_t, uint32_t>> joined;
    for (const auto& part : read) {
        if (!joined.empty() && part.first <= joined.back().second + 1) joined.back().second = std::max(joined.back().second, part.second);
        else joined.push_back(part);
    }
    read = std::move(joined);
}

void Coverage::add(const Coverage& other) {
    fields += other.fields;
    for (const auto& [path, file] : other.files) files[path].add(file);
    for (const auto& [at, ran] : other.routines) routines[at] |= ran;
    for (const auto& [id, scene] : other.scenes) {
        auto& mine = scenes[id];
        if (mine.name.empty()) mine.name = scene.name;
        mine.fields += scene.fields;
    }
    for (const auto& [id, count] : other.services) services[id] += count;
    if (!end.both() && (other.end.both() || (!end.disc && !end.memory))) end = other.end;
}

std::string Coverage::text() const {
    std::string out = "campos " + number(fields) + "\nfim " + number(end.memory) + ' ' + number(end.disc) + ' ' + (end.which ? end.which : '-') + '\n';
    for (const auto& [id, s] : scenes) out += "cena " + number(id) + ' ' + number(s.fields) + ' ' + s.name + '\n';
    for (const auto& [id, n] : services) out += "servico " + number(id) + ' ' + number(n) + '\n';
    for (const auto& [path, f] : files) {
        out += "arquivo " + number(f.sectors) + ' ';
        if (f.read.empty()) out += '-';
        for (size_t i = 0; i < f.read.size(); ++i) out += (i ? "," : "") + number(f.read[i].first) + '-' + number(f.read[i].second);
        out += ' ' + path + '\n';
    }
    for (const auto& [at, ran] : routines) out += "rotina " + address(at) + (ran ? " 1\n" : " 0\n");
    return out + "completa\n";
}

Coverage Coverage::parse(std::string_view text) {
    Coverage c;
    Reader in{text};
    for (;;) {
        auto l = in.line();
        const auto kind = word(l);
        if (kind == "completa") {
            if (!in.rest.empty()) throw std::runtime_error("texto a mais na cobertura");
            return c;
        }
        if (kind == "campos") c.fields = value(word(l));
        else if (kind == "fim") {
            c.end.memory = value(word(l));
            c.end.disc = value(word(l));
            const auto which = word(l);
            if (which.size() != 1) throw std::runtime_error("fim inválido na cobertura");
            c.end.which = which[0] == '-' ? 0 : which[0];
        } else if (kind == "cena") {
            const auto id = uint32_t(value(word(l)));
            const auto n = value(word(l));
            c.scenes[id] = {std::string(l), n};
        } else if (kind == "servico") {
            const auto id = uint32_t(value(word(l)));
            c.services[id] = value(word(l));
        } else if (kind == "arquivo") {
            File f;
            f.sectors = uint32_t(value(word(l)));
            for (auto parts = word(l); parts != "-";) {
                const size_t comma = parts.find(',');
                const auto part = parts.substr(0, comma);
                const size_t dash = std::min(part.find('-'), part.size());
                const auto first = uint32_t(value(part.substr(0, dash))), last = uint32_t(value(part.substr(std::min(dash + 1, part.size()))));
                if (last < first || last >= f.sectors || (!f.read.empty() && first <= f.read.back().second)) throw std::runtime_error("setores inválidos na cobertura");
                f.read.emplace_back(first, last);
                if (comma == std::string_view::npos) break;
                parts.remove_prefix(comma + 1);
            }
            if (l.empty()) throw std::runtime_error("falta o arquivo na cobertura");
            c.files[std::string(l)] = std::move(f);
        } else if (kind == "rotina") {
            const auto at = uint32_t(value(word(l), 16));
            c.routines[at] = value(word(l)) != 0;
        } else throw std::runtime_error("linha desconhecida na cobertura");
    }
}

// ---- The routines of an image ----

std::vector<uint32_t> findRoutines(const uint16_t* words, uint32_t count, uint32_t base) {
    using namespace hh::sh4;
    if (base & 3) throw std::invalid_argument("the image starts at a multiple of 4");
    std::vector<bool> entry(count), done(count);
    std::vector<uint32_t> found;
    // What each register holds, when the code itself loaded it from a constant.
    struct Path { uint32_t at; std::array<std::optional<uint32_t>, 16> r; };
    std::vector<Path> paths;
    auto inside = [&](uint32_t a) { return !(a & 1) && (a & 0x1fffffff) >= (base & 0x1fffffff) && ((a & 0x1fffffff) - (base & 0x1fffffff)) / 2 < count; };
    auto routine = [&](uint32_t a) {
        if (!inside(a)) return;
        const uint32_t i = ((a & 0x1fffffff) - (base & 0x1fffffff)) / 2;
        if (entry[i] || !words[i] || !lookup(words[i])) return;
        entry[i] = true;
        found.push_back(base + 2 * i);
        paths.push_back({i, {}});
    };
    auto literal = [&](uint32_t i) -> std::optional<uint32_t> {
        if (i + 1 >= count) return std::nullopt;
        return uint32_t(words[i]) | uint32_t(words[i + 1]) << 16;
    };
    // Valid code from here to a jump that does not come back. Data does not look like that for long.
    auto ends = [&](uint32_t i) {
        for (const uint32_t stop = std::min(count, i + 1024); i < stop; ++i) {
            const InstrInfo* info = words[i] ? lookup(words[i]) : nullptr;
            if (!info) return false;
            if (info->op == Op::OP_RTS || info->op == Op::OP_JMP || info->op == Op::OP_BRA || info->op == Op::OP_BRAF || info->op == Op::OP_RTE)
                return i + 1 < stop && lookup(words[i + 1]) != nullptr;
        }
        return false;
    };
    routine(base);
    for (uint32_t i = 0; i + 1 < count; i += 2) { // pointers: tables of the data and constants of the code
        const uint32_t a = *literal(i);
        if ((a >> 24) != (base >> 24) || !inside(a)) continue;
        const uint32_t to = ((a & 0x1fffffff) - (base & 0x1fffffff)) / 2;
        const uint16_t first = words[to];
        const bool saves = (first & 0xff0f) == 0x2f06 || first == 0x4f22 || (first & 0xff80) == 0x7f80; // push Rn, push PR, open the stack
        // Or it comes right after the end of another one (rts or jmp and its slot, or its constants) and runs to an end.
        const bool follows = to >= 2 && (words[to - 2] == 0x000b || (words[to - 2] & 0xf0ff) == 0x402b || words[to - 1] >> 8 == base >> 24);
        if (saves || (follows && ends(to))) routine(a);
    }
    while (!paths.empty()) {
        Path p = paths.back();
        paths.pop_back();
        for (uint32_t slot = 0; p.at < count && !done[p.at]; ++p.at) {
            const uint16_t w = words[p.at];
            const InstrInfo* info = lookup(w);
            if (!info || !w) break;
            done[p.at] = true;
            const unsigned n = w >> 8 & 15, m = w >> 4 & 15, low = w & 15;
            auto& r = p.r;
            const bool over = slot == 1; // this is the delay slot of a jump that does not come back
            if (slot) --slot;
            const auto short_ = [&] { return int32_t(int8_t(w & 0xff)); };
            const auto wide = [&] { return int32_t(int16_t(uint16_t(w << 4))) >> 4; };
            switch (info->op) {
            case Op::OP_BF: case Op::OP_BT: case Op::OP_BF_S: case Op::OP_BT_S:
                paths.push_back({uint32_t(int32_t(p.at) + 2 + short_()), r});
                break;
            case Op::OP_BRA: paths.push_back({uint32_t(int32_t(p.at) + 2 + wide()), r}); slot = 1; break;
            case Op::OP_BSR:
                routine(base + 2 * uint32_t(int32_t(p.at) + 2 + wide()));
                for (unsigned i = 0; i < 8; ++i) r[i].reset();
                break;
            case Op::OP_JSR:
                if (r[n]) routine(*r[n]);
                for (unsigned i = 0; i < 8; ++i) r[i].reset();
                break;
            case Op::OP_JMP: if (r[n]) routine(*r[n]); slot = 1; break;
            case Op::OP_BRAF: case Op::OP_RTS: case Op::OP_RTE: slot = 1; break;
            default:
                switch (w >> 12) {
                case 0xd: r[n] = literal((p.at & ~1u) + 2 + 2 * (w & 0xff)); break;
                case 0x6: if (low == 3) r[n] = r[m]; else r[n].reset(); break;
                case 0x0: if (low == 2 || low == 9 || low >= 0xa) r[n].reset(); break;
                case 0x2: if (low >= 9 && low != 0xc) r[n].reset(); break;
                case 0x3: if (low == 4 || low == 8 || low >= 0xa) r[n].reset(); break;
                case 0x4: case 0x5: case 0x7: case 0x9: case 0xe: r[n].reset(); break;
                case 0x8: case 0xc: r[0].reset(); break;
                default: break;
                }
            }
            if (over) break;
        }
    }
    std::sort(found.begin(), found.end());
    return found;
}

} // namespace ib::boot
