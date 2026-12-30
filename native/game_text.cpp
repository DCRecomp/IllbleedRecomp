// SPDX-License-Identifier: MIT
#include "ib/game_text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <exception>
#include <fstream>
#include <unordered_map>

namespace ib::native {
namespace {

namespace fs = std::filesystem;
constexpr size_t kMaxProblems = 8, kSector = 2048;
constexpr uint8_t kEnd = 0x80, kLine = 0x82, kLineBy = 0x83, kClear = 0x84, kStep = 0x86, kStretchEnd = 0x8b,
                  kInsert = 0x8c, kFixed = 0x8d, kHalf = 0x8f, kCorner = 0x90;
constexpr uint8_t kArguments[] = {0, 0, 0, 1, 0, 2, 2, 4, 1, 1, 1, 0, 0, 1, 2, 0, 0}; // from 0x80 to 0x90; 0x8e is 2 bytes in the USA data

// HREG.NTE: 11 pages of 256x256 with 4 bits per texel, 128 cells of 16x32 in each. The game reserves 0x70000 bytes for
// the file, so new pages use the compressed format of the console (18464 bytes against 32800): 16 pages fit.
constexpr size_t kPages = 11, kMostPages = 16, kPageSide = 256, kCells = 128, kCellW = 16, kCellH = 32;
constexpr size_t kPageHeader = 32, kPageBytes = kPageHeader + kPageSide * kPageSide / 2, kFirstPage = 48;
constexpr size_t kNewPageBytes = kPageHeader + 2048 + 128 * 128, kFontLimit = 0x70000;
constexpr size_t kFixedSlots = 256;     // the number after 0x8d is a byte
constexpr size_t kStringsLimit = 0x5000; // HREG.MEB, both languages together

uint32_t word(std::string_view s, size_t at) { // the caller checked the size
    uint32_t v = 0;
    for (size_t i = 4; i--;) v = v << 8 | uint8_t(s[at + i]);
    return v;
}
void putWord(std::string& s, uint32_t v) { for (int i = 0; i < 4; ++i) s += char(v >> (8 * i)); }
size_t rounded(size_t v, size_t to) { return (v + to - 1) / to * to; }
bool letterByte(char c) { return uint8_t(c) < 0x80; }

// One character of well-formed UTF-8 (language_packs.cpp refuses the other kind).
uint32_t nextLetter(std::string_view s, size_t& at) {
    const auto c = uint8_t(s[at++]);
    const int more = c < 0x80 ? 0 : c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
    uint32_t v = more ? c & (0x3fu >> more) : c;
    for (int k = 0; k < more && at < s.size(); ++k) v = v << 6 | (uint8_t(s[at++]) & 0x3f);
    return v;
}

// The cells of the letters that English and Japanese have on the disc.
std::optional<std::array<uint8_t, 2>> discCell(uint32_t c) {
    if (c >= 0xff01 && c <= 0xff5e) c -= 0xfee0; // full-width forms
    using Cell = std::array<uint8_t, 2>;
    if (c >= '0' && c <= '9') return Cell{0, uint8_t(1 + c - '0')};
    if (c >= 'A' && c <= 'Z') return Cell{0, uint8_t(11 + c - 'A')};
    if (c >= 'a' && c <= 'z') return Cell{0, uint8_t(37 + c - 'a')};
    static const std::map<uint32_t, Cell> others = {
        {' ', {0, 0}}, {0xa0, {0, 0}}, {0x3000, {0, 0}}, {'\'', {0, 63}}, {0x2018, {0, 63}}, {0x2019, {0, 63}}, {0xb7, {0, 64}}, {0x30fb, {0, 64}},
        {0x2026, {0, 65}}, {0x2013, {0, 66}}, {0x2014, {0, 66}}, {'.', {0, 67}}, {',', {0, 68}}, {':', {0, 69}}, {'!', {0, 70}}, {'?', {0, 71}},
        {0x3002, {0, 72}}, {0x3001, {0, 73}}, {'+', {0, 74}}, {'-', {0, 75}}, {0xd7, {0, 76}}, {0xf7, {0, 77}}, {'=', {0, 78}},
        {'"', {2, 127}}, {0x201c, {2, 127}}, {0x201d, {2, 127}}, {'(', {4, 26}}, {')', {4, 27}}, {'%', {6, 94}}, {'&', {6, 95}}, {'$', {7, 95}},
        {'/', {8, 6}}, {'*', {9, 40}}, {'#', {9, 41}}, {'@', {9, 42}},
        // Angle brackets, list marker and card suits. These cells are reserved by usedInEnglish.
        {0x3008, {1, 119}}, {0x3009, {1, 120}}, {0x25cf, {7, 23}},
        {0x2660, {7, 70}}, {0x2663, {7, 71}}, {0x2665, {7, 72}}, {0x2666, {7, 73}},
    };
    const auto it = others.find(c);
    return it == others.end() ? std::nullopt : std::optional(it->second);
}
bool mark(uint32_t c) { return c >= 0x300 && c < 0x370; }

// The cells of the later pages that the English messages use: they keep their drawing.
bool usedInEnglish(size_t page, size_t cell) {
    static constexpr uint8_t used[][2] = {
        {1, 8}, {1, 12}, {1, 43}, {1, 44}, {1, 45}, {1, 47}, {1, 52}, {1, 53}, {1, 57}, {1, 62}, {1, 77}, {1, 91}, {1, 119},
        {1, 120}, {2, 31}, {2, 50}, {2, 127}, {3, 7}, {3, 49}, {4, 26}, {4, 27}, {4, 39}, {4, 73}, {5, 32}, {5, 79}, {6, 22},
        {6, 94}, {6, 95}, {7, 23}, {7, 70}, {7, 71}, {7, 72}, {7, 73}, {7, 82}, {7, 95}, {8, 6}, {9, 40}, {9, 41}, {9, 42}};
    return page == 0 || std::any_of(std::begin(used), std::end(used), [&](const auto& u) { return u[0] == page && u[1] == cell; });
}
// Where a new letter can go, best first: the end of the last page, which no message has; the Japanese of the others;
// new pages; and the katakana of the first page.
const std::vector<std::array<uint8_t, 2>>& freeCells() {
    static const auto all = [] {
        std::vector<std::array<uint8_t, 2>> cells;
        const auto add = [&](size_t page, size_t from, size_t to) {
            for (size_t c = from; c < to; ++c)
                if (page >= kPages || !usedInEnglish(page, c)) cells.push_back({uint8_t(page), uint8_t(c)});
        };
        add(kPages - 1, 2, kCells);
        add(kPages - 1, 0, 2);
        for (size_t page = kPages - 2; page; --page) add(page, 0, kCells);
        for (size_t page = kPages; page < kMostPages; ++page) add(page, 0, kCells);
        for (size_t c = 79; c < kCells; ++c) cells.push_back({0, uint8_t(c)});
        return cells;
    }();
    return all;
}

// The order of the texels in the textures of the console.
size_t twiddled(size_t x, size_t y) {
    size_t at = 0;
    for (size_t bit = 0; bit < 10; ++bit) at |= (y >> bit & 1) << (2 * bit) | (x >> bit & 1) << (2 * bit + 1);
    return at;
}
// The palette of the font: the grey of each index, from 0 (black) to 15; index 0 is transparent.
constexpr uint8_t kGrey[16] = {0, 14, 13, 12, 11, 10, 15, 8, 7, 6, 5, 4, 3, 2, 1, 0};
uint8_t levelOf(uint8_t index) { return index ? std::max<uint8_t>(1, kGrey[index]) : uint8_t(0); }
uint8_t indexOf(uint8_t level) {
    if (!level) return 0;
    const int grey = level == 1 ? 0 : level == 9 ? 8 : level; // there is no 9
    for (uint8_t i = 1; i < 16; ++i) if (kGrey[i] == grey) return i;
    return 15;
}
size_t cellTexel(size_t cell, size_t x, size_t y) { return twiddled(cell % 16 * kCellW + x, cell / 16 * kCellH + y); }

LetterShape discShape(std::string_view font, std::array<uint8_t, 2> cell) {
    LetterShape out{};
    const size_t data = kFirstPage + cell[0] * kPageBytes + kPageHeader;
    for (size_t y = 0; y < kCellH; ++y) for (size_t x = 0; x < kCellW; ++x) {
        const size_t at = cellTexel(cell[1], x, y);
        out[y * kCellW + x] = levelOf(uint8_t(font[data + at / 2]) >> (at % 2 * 4) & 15);
    }
    return out;
}

struct Box { int x0 = 16, x1 = -1, y0 = 32, y1 = -1; };
Box inkOf(const LetterShape& s, uint8_t least) {
    Box b;
    for (int y = 0; y < int(kCellH); ++y) for (int x = 0; x < int(kCellW); ++x) if (s[size_t(y) * kCellW + size_t(x)] >= least) {
        b.x0 = std::min(b.x0, x); b.x1 = std::max(b.x1, x); b.y0 = std::min(b.y0, y); b.y1 = std::max(b.y1, y);
    }
    return b;
}

// What is free above a capital is less than an accent needs: the capital gets a little shorter.
LetterShape lowered(const LetterShape& s, int top) {
    const Box b = inkOf(s, 1);
    if (b.y1 < b.y0 || b.y0 >= top) return s;
    LetterShape out{};
    const double scale = double(b.y1 + 1 - b.y0) / double(b.y1 + 1 - top);
    for (int y = top; y <= b.y1; ++y) for (size_t x = 0; x < kCellW; ++x) {
        const double from = b.y0 + (y - top) * scale, to = from + scale;
        double ink = 0, grey = 0;
        for (int r = int(from); r < to && r <= b.y1; ++r) {
            const double part = std::min<double>(to, r + 1) - std::max<double>(from, r);
            const uint8_t v = s[size_t(r) * kCellW + x];
            if (v) { ink += part; grey += part * v; }
        }
        if (ink * 2 >= scale) out[size_t(y) * kCellW + x] = uint8_t(std::clamp(std::lround(grey / ink), 1l, 15l));
    }
    return out;
}

struct Accented { uint32_t letter; char base; uint16_t mark; };
constexpr Accented kAccented[] = {
    {0xc0, 'A', 0x300}, {0xc1, 'A', 0x301}, {0xc2, 'A', 0x302}, {0xc3, 'A', 0x303}, {0xc4, 'A', 0x308}, {0xc7, 'C', 0x327}, {0xc8, 'E', 0x300},
    {0xc9, 'E', 0x301}, {0xca, 'E', 0x302}, {0xcb, 'E', 0x308}, {0xcc, 'I', 0x300}, {0xcd, 'I', 0x301}, {0xce, 'I', 0x302}, {0xcf, 'I', 0x308},
    {0xd1, 'N', 0x303}, {0xd2, 'O', 0x300}, {0xd3, 'O', 0x301}, {0xd4, 'O', 0x302}, {0xd5, 'O', 0x303}, {0xd6, 'O', 0x308}, {0xd9, 'U', 0x300},
    {0xda, 'U', 0x301}, {0xdb, 'U', 0x302}, {0xdc, 'U', 0x308}, {0xdd, 'Y', 0x301}, {0x178, 'Y', 0x308},
    {0xe0, 'a', 0x300}, {0xe1, 'a', 0x301}, {0xe2, 'a', 0x302}, {0xe3, 'a', 0x303}, {0xe4, 'a', 0x308}, {0xe7, 'c', 0x327}, {0xe8, 'e', 0x300},
    {0xe9, 'e', 0x301}, {0xea, 'e', 0x302}, {0xeb, 'e', 0x308}, {0xec, 'i', 0x300}, {0xed, 'i', 0x301}, {0xee, 'i', 0x302}, {0xef, 'i', 0x308},
    {0xf1, 'n', 0x303}, {0xf2, 'o', 0x300}, {0xf3, 'o', 0x301}, {0xf4, 'o', 0x302}, {0xf5, 'o', 0x303}, {0xf6, 'o', 0x308}, {0xf9, 'u', 0x300},
    {0xfa, 'u', 0x301}, {0xfb, 'u', 0x302}, {0xfc, 'u', 0x308}, {0xfd, 'y', 0x301}, {0xff, 'y', 0x308},
};

std::optional<LetterShape> shapeOf(std::string_view font, const std::map<uint32_t, LetterShape>& shapes, uint32_t letter) {
    if (letter == 0xbf || letter == 0xa1) { // the signs of Spanish: ? and ! upside down
        const auto up = discShape(font, *discCell(letter == 0xbf ? '?' : '!'));
        const Box b = inkOf(up, 1);
        LetterShape down{};
        for (int y = b.y0; y <= b.y1; ++y) for (int x = b.x0; x <= b.x1; ++x)
            down[size_t(b.y0 + b.y1 - y) * kCellW + size_t(b.x0 + b.x1 - x)] = up[size_t(y) * kCellW + size_t(x)];
        return down;
    }
    const auto accented = std::find_if(std::begin(kAccented), std::end(kAccented), [&](const Accented& a) { return a.letter == letter; });
    if (accented == std::end(kAccented)) {
        const auto own = shapes.find(letter);
        return own == shapes.end() || letter == ' ' || mark(letter & ~kCapitalMark) ? std::nullopt : std::optional(own->second);
    }
    const bool capital = accented->base < 'a', below = accented->mark == 0x327;
    const auto over = shapes.find(accented->mark | (capital ? kCapitalMark : 0u));
    if (over == shapes.end()) return std::nullopt;
    LetterShape out = discShape(font, *discCell(uint32_t(accented->base)));
    if (accented->base == 'i') std::fill_n(out.begin(), 11 * kCellW, uint8_t(0)); // without its dot
    if (capital && !below) out = lowered(out, 6);
    // The mark goes to the middle of the letter; where both have ink, the lighter one stays.
    const Box letterBox = inkOf(out, 2), markBox = inkOf(over->second, 2);
    const int shift = (letterBox.x0 + letterBox.x1 - markBox.x0 - markBox.x1 + 1) >> 1;
    for (int y = 0; y < int(kCellH); ++y) for (int x = 0; x < int(kCellW); ++x) {
        const int to = x + shift;
        if (to < 0 || to >= int(kCellW)) continue;
        auto& texel = out[size_t(y) * kCellW + size_t(to)];
        texel = std::max(texel, over->second[size_t(y) * kCellW + size_t(x)]);
    }
    return out;
}

std::optional<std::string> readGameFile(const fs::path& file, uint64_t limit) {
    std::error_code ec;
    const uint64_t size = fs::file_size(file, ec);
    if (ec || size > limit) return std::nullopt;
    std::string bytes(size_t(size), '\0');
    std::ifstream in(file, std::ios::binary);
    if (!in || !in.read(bytes.data(), std::streamsize(bytes.size()))) return std::nullopt;
    return bytes;
}
bool endsWith(std::string_view name, std::string_view end) { return name.size() >= end.size() && name.substr(name.size() - end.size()) == end; }

// The first section table of HREG: each offset leads to another table.
bool hasSections(std::string_view file, std::vector<size_t>& at) {
    if (file.size() < 8) return false;
    const uint32_t count = word(file, 0);
    if (!count || count > (file.size() - 4) / 4) return false;
    for (uint32_t i = 0; i < count; ++i) {
        const size_t start = word(file, 4 + size_t(i) * 4);
        if (start < 4 + size_t(count) * 4 || start > file.size() || file.size() - start < 8 || (!at.empty() && start <= at.back())) return false;
        const uint32_t inner = word(file, start);
        if (!inner || inner > (file.size() - start - 4) / 4 || word(file, start + 4) != 4 + inner * 4) return false;
        at.push_back(start);
    }
    return true;
}

// A file of messages taken apart, to be put together again with other ones.
struct MessageFile {
    std::string name, original;
    std::vector<std::vector<std::string>> sections; // more than one only in HREG
    std::vector<std::string> shared;                // called by the messages with 0x8d and their position here
    bool event = false, parts = false;
    size_t translated = 0;

    static std::optional<MessageFile> open(std::string name, std::string bytes) {
        MessageFile f;
        f.event = endsWith(name, ".EVE");
        f.name = std::move(name);
        f.original = std::move(bytes);
        std::vector<size_t> starts;
        f.parts = !f.event && hasSections(f.original, starts);
        for (size_t s = 0; s < (f.parts ? starts.size() : 1); ++s) {
            const auto table = messageTable(f.original, f.name, f.parts ? std::optional(uint32_t(s)) : std::nullopt);
            const auto messages = table ? readMessages(std::string_view(f.original).substr(table->at, table->size)) : std::nullopt;
            if (!messages) return std::nullopt;
            auto& section = f.sections.emplace_back();
            for (const auto m : *messages) section.emplace_back(m);
        }
        return f;
    }
    std::string bytes() const {
        if (event) {
            const auto table = *messageTable(original, name, std::nullopt); // it was there in open()
            const size_t block = table.at - 8;
            const std::string messages = table_();
            std::string out = original.substr(0, block) + "CMCK";
            putWord(out, uint32_t(messages.size()));
            out += messages;
            // The block after it only fills up to 32 bytes.
            out += "POF0";
            const size_t fill = rounded(out.size() + 4, 32) - (out.size() + 4);
            putWord(out, uint32_t(fill));
            out.append(fill, '\0');
            size_t rest = table.at + table.size;
            if (std::string_view(original).substr(rest, 4) == "POF0" && original.size() - rest >= 8) rest += 8 + word(original, rest + 4);
            if (rest < original.size()) out += original.substr(rest);
            return out;
        }
        if (!parts) return table_();
        std::string head, body;
        putWord(head, uint32_t(sections.size()));
        for (const auto& s : sections) {
            putWord(head, uint32_t(4 + 4 * sections.size() + body.size()));
            body += writeMessages(s);
        }
        return head + body;
    }
    // Whether the game can find the shared stretches where bytes() puts them.
    bool sharedReachable() const {
        const size_t last = firstShared() + shared.size() - 1;
        std::string start = sections[0][0].substr(0, 4);
        start.resize(4, '\0');
        const uint32_t count = word(start, 0);
        return shared.empty() || (last < kFixedSlots && count > last && count < 0x80000000u);
    }
    size_t firstShared() const { return rounded(sections[0][0].size(), 4) / 4 - 1; }
private:
    // For 0x8d the game takes the table in use as one with sections: the first offset leads to a table {count, offsets}.
    // In a file without sections that is message 0, whose first four bytes make a large count. So the offsets of the
    // shared stretches go right after message 0, and their numbers start where it ends.
    std::string table_() const {
        if (shared.empty()) return writeMessages(sections[0]);
        const size_t first = firstShared();
        auto messages = sections[0];
        for (auto& m : messages) for (size_t at = 0; at < m.size();) {
            const auto c = uint8_t(m[at]);
            if (c == kFixed) m[at + 1] = char(first + uint8_t(m[at + 1]));
            if (c == kEnd || c == kStretchEnd) break;
            at += c < 0x80 ? 2 : 1 + size_t(kArguments[c - 0x80]);
        }
        auto& start = messages[0];
        start.resize(rounded(start.size(), 4), '\0');
        std::string stretches;
        const size_t offsets = start.size();
        for (const auto& text : shared) {
            putWord(start, uint32_t(offsets + 4 * shared.size() + stretches.size()));
            stretches += text;
        }
        start += stretches;
        return writeMessages(messages);
    }
};

size_t countCode(std::string_view message, uint8_t code) {
    size_t n = 0;
    for (size_t at = 0; at < message.size();) {
        const auto c = uint8_t(message[at]);
        if (c < 0x80) { at += 2; continue; }
        n += c == code;
        if (c == kEnd || c == kStretchEnd || c > kCorner) break;
        at += 1 + size_t(kArguments[c - 0x80]);
    }
    return n;
}

// Words that repeat go once to the file, and the messages call them with 0x8d and their number: two bytes. The reader
// of the diaries has 32768 bytes, and its English already takes 32452.
class SharedWords {
public:
    explicit SharedWords(const std::vector<std::string>& messages) {
        for (const auto& m : messages) {
            auto& parts = messages_.emplace_back();
            for (size_t at = 0; at < m.size();) {
                size_t end = at;
                while (end + 1 < m.size() && letterByte(m[end])) end += 2;
                if (end > at) { parts.push_back({m.substr(at, end - at), true}); at = end; continue; }
                const auto c = uint8_t(m[at]);
                end = std::min(m.size(), at + 1 + (c >= 0x80 && c <= kCorner ? kArguments[c - 0x80] : 0));
                parts.push_back({m.substr(at, end - at), false});
                at = end;
                if (c == kEnd || c == kStretchEnd) break;
            }
        }
    }
    std::vector<std::string> messages() const {
        std::vector<std::string> out;
        for (const auto& parts : messages_) { auto& m = out.emplace_back(); for (const auto& p : parts) m += p.bytes; }
        return out;
    }
    // The stretch that saves the most; empty when none does.
    std::string best() const {
        std::unordered_map<std::string_view, size_t> times;
        for (const auto& parts : messages_) for (const auto& p : parts) if (p.letters) {
            const std::string_view run = p.bytes;
            std::vector<size_t> words{0}; // where each word starts, and the end
            for (size_t i = 2; i < run.size(); i += 2) if (!space(run, i) && space(run, i - 2)) words.push_back(i);
            words.push_back(run.size());
            for (size_t a = 0; a + 1 < words.size(); ++a) for (size_t b = a + 1; b < words.size() && b <= a + 3; ++b) {
                const auto whole = run.substr(words[a], words[b] - words[a]);
                if (whole.size() < kInsertedBytes) ++times[whole];
                size_t bare = whole.size();
                while (bare && space(whole, bare - 2)) bare -= 2;
                if (bare && bare < whole.size() && bare < kInsertedBytes) ++times[whole.substr(0, bare)];
            }
        }
        std::string_view found;
        size_t most = 0;
        for (const auto& [text, n] : times) {
            const size_t gain = n * (text.size() - 2), cost = text.size() + 5;
            if (gain <= cost) continue;
            if (gain - cost > most || (gain - cost == most && text < found)) { most = gain - cost; found = text; }
        }
        return std::string(found);
    }
    void share(const std::string& text, uint8_t number) {
        for (auto& parts : messages_) {
            std::vector<Part> out;
            for (auto& p : parts) {
                size_t from = 0;
                if (p.letters) for (size_t at = 0; (at = p.bytes.find(text, at)) != std::string::npos;) {
                    if (at % 2) { ++at; continue; } // half a letter
                    if (at > from) out.push_back({p.bytes.substr(from, at - from), true});
                    out.push_back({std::string{char(kFixed), char(number)}, false});
                    from = at += text.size();
                }
                if (!from) out.push_back(std::move(p));
                else if (from < p.bytes.size()) out.push_back({p.bytes.substr(from), true});
            }
            parts = std::move(out);
        }
    }
private:
    struct Part { std::string bytes; bool letters; };
    static bool space(std::string_view s, size_t at) { return !s[at] && !s[at + 1]; }
    std::vector<std::vector<Part>> messages_;
};

std::vector<uint8_t> asBytes(const std::string& s) { return {s.begin(), s.end()}; }

} // namespace

size_t messageLength(std::string_view bytes) {
    for (size_t at = 0; at < bytes.size();) {
        const auto c = uint8_t(bytes[at]);
        if (c > kCorner) return 0;
        at += c < 0x80 ? 2 : 1 + size_t(kArguments[c - 0x80]);
        if (at > bytes.size()) return 0;
        if (c == kEnd || c == kStretchEnd) return at;
    }
    return 0;
}

std::optional<std::vector<std::string_view>> readMessages(std::string_view table) {
    if (table.size() < 4) return std::nullopt;
    const uint32_t count = word(table, 0);
    if (count > (table.size() - 4) / 4) return std::nullopt;
    std::vector<std::string_view> out;
    for (uint32_t i = 0; i < count; ++i) {
        const size_t start = word(table, 4 + size_t(i) * 4), end = i + 1 < count ? word(table, 8 + size_t(i) * 4) : table.size();
        if (start < 4 + size_t(count) * 4 || end <= start || end > table.size()) return std::nullopt;
        out.push_back(table.substr(start, end - start));
    }
    return out;
}
std::string writeMessages(const std::vector<std::string>& messages) {
    std::string head, body;
    putWord(head, uint32_t(messages.size()));
    for (const auto& m : messages) {
        putWord(head, uint32_t(4 + 4 * messages.size() + body.size()));
        body += m;
        body.append(rounded(m.size(), 4) - m.size(), '\0');
    }
    return head + body;
}

std::optional<MessageTable> messageTable(std::string_view file, std::string_view name, std::optional<uint32_t> section) {
    if (endsWith(name, ".EVE")) {
        if (section) return std::nullopt;
        size_t at = 0;
        for (int blocks = 0; at + 8 <= file.size();) {
            const auto tag = file.substr(at, 4);
            const size_t size = word(file, at + 4);
            if ((tag != "CMCK" && tag != "POF0") || size > file.size() - at - 8) break;
            if (tag == "CMCK" && ++blocks == 3) return MessageTable{at + 8, size}; // commands, Japanese, English
            at += 8 + size;
        }
        return std::nullopt;
    }
    std::vector<size_t> starts;
    if (!hasSections(file, starts)) return section ? std::nullopt : std::optional(MessageTable{0, file.size()});
    if (!section || *section >= starts.size()) return std::nullopt;
    const size_t end = *section + 1 < starts.size() ? starts[*section + 1] : file.size();
    return MessageTable{starts[*section], end - starts[*section]};
}

std::vector<std::string> fixedStretches(std::string_view file, std::string_view name) {
    std::vector<std::string> out;
    const bool event = endsWith(name, ".EVE");
    const auto table = event ? messageTable(file, name, std::nullopt) : std::optional(MessageTable{0, file.size()});
    if (!table || table->size < 8) return out;
    const auto all = file.substr(table->at, table->size);
    const size_t start = word(all, 4); // of the first section, or of message 0
    if (start > all.size() || all.size() - start < 4) return out;
    const auto first = all.substr(start);
    const size_t count = std::min<size_t>(word(first, 0), kFixedSlots);
    for (size_t n = 0; n < count && 8 + 4 * n <= first.size(); ++n) {
        const size_t at = word(first, 4 + 4 * n);
        const size_t length = at < first.size() ? messageLength(first.substr(at)) : 0;
        out.emplace_back(first.substr(length ? at : 0, length));
    }
    return out;
}

std::optional<std::map<uint32_t, LetterShape>> readLetterShapes(std::string_view file) {
    constexpr std::string_view magic = "IBLETRAS";
    constexpr size_t entry = 4 + 16 * 32 / 2;
    if (!file.starts_with(magic) || file.size() < 12) return std::nullopt;
    const size_t count = word(file, 8);
    if (count > 8192 || file.size() != 12 + count * entry) return std::nullopt;
    std::map<uint32_t, LetterShape> out;
    for (size_t i = 0; i < count; ++i) {
        const auto one = file.substr(12 + i * entry, entry);
        auto& shape = out[word(one, 0)];
        for (size_t t = 0; t < shape.size(); ++t) shape[t] = uint8_t(one[4 + t / 2]) >> (t % 2 * 4) & 15;
    }
    return out;
}

std::optional<GameLetters> GameLetters::build(std::string_view font, const std::map<uint32_t, LetterShape>& shapes,
                                              const std::map<uint32_t, size_t>& used) {
    if (font.size() != kFirstPage + kPages * kPageBytes || word(font, 0) != kPages) return std::nullopt;
    for (size_t i = 0; i < kPages; ++i) if (word(font, 4 + i * 4) != kFirstPage + i * kPageBytes) return std::nullopt;
    GameLetters out;
    out.font_ = font;
    std::vector<std::pair<uint32_t, size_t>> order(used.begin(), used.end());
    std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    auto free = freeCells().begin();
    for (const auto& [letter, times] : order) {
        if (discCell(letter) || free == freeCells().end()) continue;
        if (auto shape = shapeOf(font, shapes, letter)) {
            out.added_[letter] = *free++;
            out.drawn_[letter] = *shape;
        }
    }
    return out;
}
std::optional<std::array<uint8_t, 2>> GameLetters::cell(uint32_t letter) const {
    if (const auto disc = discCell(letter)) return disc;
    const auto it = added_.find(letter);
    return it == added_.end() ? std::nullopt : std::optional(it->second);
}
size_t GameLetters::pages() const {
    size_t pages = kPages;
    for (const auto& [letter, cell] : added_) pages = std::max<size_t>(pages, cell[0] + 1u);
    return pages;
}
std::string GameLetters::file() const {
    if (added_.empty()) return font_;
    std::string old = font_.substr(kFirstPage);
    std::vector<std::vector<uint8_t>> fresh(pages() - kPages, std::vector<uint8_t>(kPageSide * kPageSide));
    for (const auto& [letter, cell] : added_) {
        const auto& shape = drawn_.at(letter);
        for (size_t y = 0; y < kCellH; ++y) for (size_t x = 0; x < kCellW; ++x) {
            const uint8_t level = shape[y * kCellW + x];
            if (cell[0] >= kPages) {
                fresh[cell[0] - kPages][(cell[1] / 16 * kCellH + y) * kPageSide + cell[1] % 16 * kCellW + x] = level;
                continue;
            }
            const size_t at = cellTexel(cell[1], x, y);
            auto& two = old[cell[0] * kPageBytes + kPageHeader + at / 2];
            two = char(at % 2 ? (uint8_t(two) & 0x0f) | indexOf(level) << 4 : (uint8_t(two) & 0xf0) | indexOf(level));
        }
    }
    std::string out;
    const size_t count = kPages + fresh.size(), first = rounded(4 + 4 * count, 16);
    putWord(out, uint32_t(count));
    for (size_t i = 0; i < count; ++i) putWord(out, uint32_t(first + std::min(i, kPages) * kPageBytes + (i > kPages ? i - kPages : 0) * kNewPageBytes));
    out.append(first - out.size(), '\0');
    out += old;
    // A new page: blocks of 2x2 texels, by their number in a list of 256. With four colours (none, black, grey and
    // light) the list has every block there is, so nothing is lost beyond the greys.
    for (size_t i = 0; i < fresh.size(); ++i) {
        out += "GBIX";
        putWord(out, 8);
        putWord(out, uint32_t(0x7d02 + kPages + i) << 16); // the numbers go on from the ones of the disc
        putWord(out, 0);
        out += "PVRT";
        putWord(out, uint32_t(kNewPageBytes - kPageHeader + 8));
        putWord(out, 0x302); // ARGB4444, by list, twiddled
        putWord(out, uint32_t(kPageSide | kPageSide << 16));
        static constexpr uint16_t colours[4] = {0x0000, 0xf000, 0xf888, 0xfeee};
        for (size_t block = 0; block < 256; ++block) for (size_t t = 0; t < 4; ++t) {
            const uint16_t c = colours[block >> (2 * t) & 3];
            out += char(c);
            out += char(c >> 8);
        }
        const auto colour = [&](size_t x, size_t y) {
            const uint8_t level = fresh[i][y * kPageSide + x];
            return size_t(!level ? 0 : level < 5 ? 1 : level < 11 ? 2 : 3);
        };
        std::string blocks(128 * 128, '\0');
        for (size_t y = 0; y < 128; ++y) for (size_t x = 0; x < 128; ++x)
            blocks[twiddled(x, y)] = char(colour(2 * x, 2 * y) | colour(2 * x, 2 * y + 1) << 2 | colour(2 * x + 1, 2 * y) << 4 | colour(2 * x + 1, 2 * y + 1) << 6);
        out += blocks;
    }
    return out;
}

void countLetters(std::string_view text, std::map<uint32_t, size_t>& used) {
    for (size_t at = 0; at < text.size();) {
        if (text[at] == '{') { at = std::min(text.find('}', at), text.size() - 1) + 1; continue; }
        const uint32_t c = nextLetter(text, at);
        if (c != '\n' && c != ' ') ++used[c];
    }
}

std::optional<std::string> encodeText(std::string_view text, const GameLetters& letters, uint8_t end, std::string& why) {
    std::string out;
    for (size_t at = 0; at < text.size();) {
        if (text[at] == '\n') { out += char(kLine); ++at; continue; }
        if (text[at] == '{') {
            std::string codes;
            size_t i = at + 1;
            const auto digit = [](char c) { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; };
            for (; i + 1 < text.size() && text[i] != '}'; i += 2) codes += char(digit(text[i]) << 4 | digit(text[i + 1]));
            at = i + 1;
            // Whole codes only: half of one would take the next letter with it. The end is not for the text to give.
            for (size_t c = 0; c < codes.size();) {
                const auto code = uint8_t(codes[c]);
                if (code <= kEnd || code > kCorner || code == kStretchEnd || code == kFixed) { why = "codigo que nao pode estar no texto"; return std::nullopt; }
                c += 1 + size_t(kArguments[code - 0x80]);
                if (c > codes.size()) { why = "codigo sem o valor dele"; return std::nullopt; }
            }
            out += codes;
            continue;
        }
        const uint32_t letter = nextLetter(text, at);
        const auto cell = letters.cell(letter);
        if (!cell) {
            char name[16];
            std::snprintf(name, sizeof name, "U+%04X", unsigned(letter));
            why = std::string("letra sem desenho, ") + name;
            return std::nullopt;
        }
        out += char((*cell)[0]);
        out += char((*cell)[1]);
    }
    out += char(end);
    return out;
}

TextExtent measureText(std::string_view message, const std::vector<std::string>& fixed, size_t insertedLetters) {
    struct Place { std::string_view text; size_t at = 0; std::string_view back; size_t backAt = 0; };
    float step = 30, line = 38;
    // One code or letter further; nothing at the end of the message.
    const auto next = [&](Place& p) -> std::optional<std::string_view> {
        while (p.at < p.text.size()) {
            const auto c = uint8_t(p.text[p.at]);
            const size_t size = c < 0x80 ? 2 : c <= kCorner ? 1 + size_t(kArguments[c - 0x80]) : 1;
            if (c == kEnd || p.at + size > p.text.size()) return std::nullopt;
            const auto item = p.text.substr(p.at, size);
            p.at += size;
            if (c == kStretchEnd) {
                if (p.back.empty()) return std::nullopt;
                p.text = p.back; p.at = p.backAt; p.back = {};
                continue;
            }
            if (c == kFixed) {
                if (!p.back.empty() || uint8_t(item[1]) >= fixed.size()) return std::nullopt;
                p.back = p.text; p.backAt = p.at;
                p.text = fixed[uint8_t(item[1])]; p.at = 0;
                continue;
            }
            return item;
        }
        return std::nullopt;
    };
    const auto steps = [&](std::string_view item) { // the codes that change the step, in the measure and in the drawing
        if (uint8_t(item[0]) == kStep) { step = uint8_t(item[1]); line = uint8_t(item[2]); }
        if (uint8_t(item[0]) == kHalf) step = 15;
    };
    TextExtent out;
    Place here{message};
    bool centred = true, started = false;
    float width = 0, measured = 0, y = 0;
    size_t letters = 0;
    const auto finish = [&] {
        out.width = std::max({out.width, width, measured});
        if (started) { out.height = std::max(out.height, y); ++out.lines; }
        started = false;
        width = measured = 0;
    };
    for (Place before = here;; before = here) {
        const auto item = next(here);
        if (!item) break;
        const auto c = uint8_t((*item)[0]);
        if (c < 0x80) {
            if (!started && centred) { // the game measures the whole line at its first letter, and keeps the step it ends with
                for (Place ahead = before;;) {
                    const auto a = next(ahead);
                    if (!a || uint8_t((*a)[0]) == kLine || uint8_t((*a)[0]) == kLineBy || uint8_t((*a)[0]) > kCorner) break;
                    if (letterByte((*a)[0])) measured += step;
                    else if (uint8_t((*a)[0]) == kInsert) measured += step * float(insertedLetters);
                    else steps(*a);
                }
            }
            started = true;
            width += step;
            out.letters = std::max(out.letters, ++letters);
        } else if (c == kLine || c == kLineBy) {
            const float by = c == kLine ? line : float(uint8_t((*item)[1]));
            finish();
            y += by;
        } else if (c == kClear) {
            finish();
            y = 0;
            letters = 0;
        } else {
            steps(*item);
            if (c == kCorner) centred = false;
            if (c == kInsert) {
                ++out.inserted;
                width += step * float(insertedLetters);
                out.letters = std::max(out.letters, letters += insertedLetters);
            }
        }
    }
    finish();
    return out;
}

size_t messageFileLimit(std::string_view name) {
    if (endsWith(name, "_TMES.MEB")) return 0x8000;
    if (endsWith(name, "ERMES.MEB")) return 4000;
    if (endsWith(name, "_WMES.MEB")) return 1000;
    if (endsWith(name, "_HREG.MEB")) return kStringsLimit - kSector; // the least that the other language takes, in whole sectors
    return 0x10000;
}

TranslatedFiles TranslatedFiles::make(const LanguagePack& pack, const LanguageTexts& texts, const fs::path& gameFiles) {
    TranslatedFiles out;
    const std::string strings = "AMAZON/ME_HREG.MEB", otherStrings = "AMAZON/MJ_HREG.MEB", fontName = "AMAZON/HREG.NTE";
    const auto refuse = [&](size_t messages, std::string why) {
        out.refused += messages;
        if (out.problems.size() < kMaxProblems) out.problems.push_back(std::move(why));
    };
    try {
        if (texts.texts.empty()) return out;
        const auto font = readGameFile(gameFiles / fs::path(fontName), kFontLimit);
        const auto shapesFile = readGameFile(pack.dir / "letras.bin", 4 << 20);
        const auto shapes = shapesFile ? readLetterShapes(*shapesFile) : std::nullopt;
        if (shapesFile && !shapes) refuse(0, "letras.bin nao pode ser lido");
        std::map<uint32_t, size_t> used;
        for (const auto& t : texts.texts) countLetters(t.text, used);
        const auto letters = font ? GameLetters::build(*font, shapes.value_or(std::map<uint32_t, LetterShape>{}), used) : std::nullopt;
        if (!letters) { refuse(texts.texts.size(), "a fonte do disco e outra"); return out; }

        std::map<std::string, std::optional<MessageFile>, std::less<>> open;
        // A few strings are in the player's own boot image rather than a message table. The pack names
        // their byte range with the same offset form as other disc files; only fixed, NUL-terminated ASCII
        // slots in the supported USA executable are accepted here.
        std::map<std::string, std::string, std::less<>> rawFiles;
        std::map<std::string, std::vector<std::pair<size_t, size_t>>, std::less<>> rawRanges;
        size_t rawTranslated = 0;
        const auto file = [&](const std::string& name) -> std::optional<MessageFile>& {
            auto it = open.find(name);
            if (it == open.end()) {
                auto bytes = readGameFile(gameFiles / fs::path(name), 0x10000);
                it = open.emplace(name, bytes ? MessageFile::open(name, std::move(*bytes)) : std::nullopt).first;
            }
            return it->second;
        };

        for (const auto& t : texts.texts) {
            const size_t hash = t.address.find('#'), atMark = t.address.find('@');
            const size_t mark = std::min(hash == std::string::npos ? t.address.size() : hash,
                                         atMark == std::string::npos ? t.address.size() : atMark);
            std::string name = t.address.substr(0, mark);
            for (char& c : name) if (c >= 'a' && c <= 'z') c = char(c - 32);
            const auto stop = [&](const std::string& why) { refuse(1, t.address + ": " + why); };
            if (atMark != std::string::npos) {
                if (name != "1ST_READ.BIN" || atMark + 1 >= t.address.size() || t.address[atMark + 1] != '0' ||
                    atMark + 2 >= t.address.size() || t.address[atMark + 2] != 'x') {
                    stop("este trecho do executavel nao pode ser traduzido");
                    continue;
                }
                const size_t plus = t.address.find('+', atMark + 3);
                if (plus == std::string::npos) { stop("tamanho do trecho invalido"); continue; }
                size_t offset = 0, length = 0;
                try {
                    const auto first = std::string_view(t.address).substr(atMark + 3, plus - atMark - 3);
                    const auto second = std::string_view(t.address).substr(plus + 1);
                    size_t usedFirst = 0, usedSecond = 0;
                    offset = std::stoul(std::string(first), &usedFirst, 16);
                    length = std::stoul(std::string(second), &usedSecond, 16);
                    if (usedFirst != first.size() || usedSecond != second.size() || !length) throw std::invalid_argument("range");
                } catch (...) { stop("trecho do executavel invalido"); continue; }
                if (std::find(std::begin(kCompiledTextSlots), std::end(kCompiledTextSlots), std::pair{offset, length}) ==
                    std::end(kCompiledTextSlots)) {
                    stop("o trecho nao e um dos textos fixos conhecidos");
                    continue;
                }
                auto raw = rawFiles.find(name);
                if (raw == rawFiles.end()) {
                    auto bytes = readGameFile(gameFiles / fs::path(name), 2 << 20);
                    if (!bytes) { stop("executavel do disco nao pode ser lido"); continue; }
                    raw = rawFiles.emplace(name, std::move(*bytes)).first;
                }
                auto& bytes = raw->second;
                if (offset > bytes.size() || length > bytes.size() - offset || t.text.empty() || t.text.size() >= length) {
                    stop("texto nao cabe no trecho ASCII reservado");
                    continue;
                }
                // These draws bypass GameLetters. The camera (0x8c07f1a4) also draws digits.
                // The bonus game (0x8c097b4e) skips lowercase letters without drawing anything.
                const bool camera = offset < 0x91b80;
                const auto visible = [camera](char c) {
                    return (c >= 'A' && c <= 'Z') || (camera && c >= '0' && c <= '9');
                };
                if (std::none_of(t.text.begin(), t.text.end(), visible) ||
                    std::any_of(t.text.begin(), t.text.end(), [&](char c) { return c != ' ' && !visible(c); })) {
                    stop("caractere sem desenho na fonte deste trecho");
                    continue;
                }
                const size_t end = offset + length;
                auto& ranges = rawRanges[name];
                if (std::any_of(ranges.begin(), ranges.end(), [&](const auto& r) { return offset < r.second && r.first < end; })) {
                    stop("trecho do executavel repetido ou sobreposto");
                    continue;
                }
                const auto original = std::string_view(bytes).substr(offset, length);
                const size_t nul = original.find('\0');
                if (nul == std::string_view::npos ||
                    std::any_of(original.begin() + std::ptrdiff_t(nul + 1), original.end(), [](char c) { return c != '\0'; })) {
                    stop("o trecho do executavel nao e uma cadeia ASCII fixa");
                    continue;
                }
                std::fill(bytes.begin() + std::ptrdiff_t(offset), bytes.begin() + std::ptrdiff_t(end), '\0');
                std::copy(t.text.begin(), t.text.end(), bytes.begin() + std::ptrdiff_t(offset));
                ranges.emplace_back(offset, end);
                ++rawTranslated;
                continue;
            }
            if (hash == std::string::npos || (!endsWith(name, ".MEB") && !endsWith(name, ".EVE"))) { stop("este arquivo ainda nao pode ser traduzido"); continue; }
            auto& f = file(name);
            if (!f) { stop("este arquivo nao pode ser lido"); continue; }
            // language_packs.cpp found the message by this address, so the numbers are good; checked all the same.
            const size_t dot = t.address.find('.', hash);
            const size_t section = dot == std::string::npos ? 0 : size_t(std::stoul(t.address.substr(hash + 1)));
            const size_t index = size_t(std::stoul(t.address.substr((dot == std::string::npos ? hash : dot) + 1)));
            if (section >= f->sections.size() || index >= f->sections[section].size()) { stop("o disco nao tem esta mensagem"); continue; }
            auto& message = f->sections[section][index];
            const size_t length = messageLength(message);
            if (!length) { stop("a mensagem do disco nao pode ser lida"); continue; }
            const auto end = uint8_t(message[length - 1]);
            std::string why;
            auto bytes = encodeText(t.text, *letters, end, why);
            if (!bytes) { stop(why); continue; }
            const auto size = measureText(*bytes, {});
            if (countCode(*bytes, kInsert) != countCode(message, kInsert)) { stop("faltam ou sobram trechos do jogo, {8c}"); continue; }
            if (size.letters > kLettersAtOnce) { stop("mais de 224 letras ao mesmo tempo"); continue; }
            if (end == kStretchEnd && bytes->size() > kInsertedBytes) { stop("trecho com mais de 64 bytes"); continue; }
            message = std::move(*bytes);
            ++f->translated;
        }

        // HREG: the game keeps the Japanese and the English one after the other in the same space. The Japanese is never
        // shown, so it gives its space up when the other needs it.
        const auto japanese = readGameFile(gameFiles / fs::path(otherStrings), 0x10000);
        auto spare = japanese ? MessageFile::open(otherStrings, *japanese) : std::nullopt;
        if (spare) for (auto& s : spare->sections) for (auto& m : s) {
            const size_t length = messageLength(m);
            m = std::string(1, length ? m[length - 1] : char(kEnd));
        }
        const auto room = [](size_t other) { return other > kStringsLimit ? size_t(0) : (kStringsLimit - rounded(other, 32)) / kSector * kSector; };
        const size_t most = spare ? room(spare->bytes().size()) : 0;
        const auto giveUp = [&](MessageFile& f, const std::string& why) {
            refuse(f.translated, f.name + ": " + why);
            f = *MessageFile::open(f.name, f.original);
        };
        if (auto& hreg = file(strings); hreg && hreg->translated && hreg->bytes().size() > most) giveUp(*hreg, "nao cabe no espaco do jogo");

        for (auto& [name, f] : open) {
            if (!f || name == strings || !f->translated || f->bytes().size() <= messageFileLimit(name)) continue;
            SharedWords words(f->sections[0]);
            bool fits = false;
            while (!f->parts && !fits && f->shared.size() < kFixedSlots) {
                const std::string text = words.best();
                if (text.empty()) break;
                words.share(text, uint8_t(f->shared.size()));
                f->shared.push_back(text + char(kStretchEnd));
                f->sections[0] = words.messages();
                fits = f->bytes().size() <= messageFileLimit(name);
            }
            if (fits && f->sharedReachable()) { out.shared += f->shared.size(); continue; }
            giveUp(*f, "nao cabe no espaco do jogo");
        }

        for (const auto& [name, f] : open) {
            if (!f || !f->translated) continue;
            out.shown += f->translated;
            const std::string bytes = f->bytes();
            if (name == strings && bytes.size() > room(japanese->size())) out.files[otherStrings] = asBytes(spare->bytes());
            out.files[name] = asBytes(bytes);
        }
        for (const auto& [name, bytes] : rawFiles) {
            if (rawRanges[name].empty()) continue;
            out.files[name] = asBytes(bytes);
            out.shown += rawTranslated;
        }
        if (out.shown && letters->changed()) {
            out.files[fontName] = asBytes(letters->file());
            out.letters = letters->added();
            out.pages = letters->pages();
        }
        if (!out.shown) out.files.clear();
    } catch (const std::exception& e) {
        out = {};
        refuse(texts.texts.size(), std::string("textos do idioma: ") + e.what());
    }
    return out;
}

} // namespace ib::native
