// SPDX-License-Identifier: MIT
#include "ib/language_packs.hpp"
#include "ib/save_store.hpp"
#include "ib/toml_text.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <fstream>
#include <map>
#include <span>
#include <unordered_set>

namespace ib::native {
namespace {

namespace fs = std::filesystem;
constexpr uint64_t kMaxManifest = 64 << 10, kMaxTexts = 16 << 20, kMaxGameFile = 16 << 20;
constexpr size_t kMaxText = 8192, kMaxProblems = 8;

char lower(char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; }
bool same(std::string_view a, std::string_view b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) { return lower(x) == lower(y); });
}

std::optional<std::string> readFile(const fs::path& file, uint64_t limit) {
    std::error_code ec;
    const uint64_t size = fs::file_size(file, ec);
    if (ec || size > limit) return std::nullopt;
    std::string bytes(size_t(size), '\0');
    std::ifstream in(file, std::ios::binary);
    if (!in || !in.read(bytes.data(), std::streamsize(bytes.size()))) return std::nullopt;
    return bytes;
}

std::optional<uint32_t> number(std::string_view digits, int base) {
    uint32_t value = 0;
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), value, base);
    if (digits.empty() || error != std::errc() || end != digits.data() + digits.size()) return std::nullopt;
    return value;
}

// Well-formed UTF-8: no overlong form, no surrogate, nothing cut.
bool utf8(std::string_view s) {
    for (size_t i = 0; i < s.size();) {
        const auto c = uint8_t(s[i]);
        const int more = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
        if (more < 0 || i + size_t(more) >= s.size()) return false;
        uint32_t v = more ? c & (0x3fu >> more) : c;
        for (int k = 1; k <= more; ++k) {
            const auto next = uint8_t(s[i + size_t(k)]);
            if ((next & 0xc0) != 0x80) return false;
            v = v << 6 | (next & 0x3f);
        }
        constexpr uint32_t least[] = {0, 0x80, 0x800, 0x10000};
        if (v < least[more] || v > 0x10ffff || (v >= 0xd800 && v < 0xe000)) return false;
        i += size_t(more) + 1;
    }
    return true;
}

// A translation as it is in the file: "\n" and "\\" are the escapes, and {hex} is a code of the game.
bool readText(std::string_view raw, std::string& out) {
    if (raw.empty() || raw.size() > kMaxText || !utf8(raw)) return false;
    for (size_t i = 0; i < raw.size(); ++i) {
        const char c = raw[i];
        if (uint8_t(c) < 0x20 || c == '}') return false;
        if (c == '\\') {
            if (++i == raw.size() || (raw[i] != 'n' && raw[i] != '\\')) return false;
            out += raw[i] == 'n' ? '\n' : '\\';
        } else if (c == '{') {
            const size_t end = raw.find('}', i);
            if (end == std::string_view::npos) return false;
            const auto code = raw.substr(i + 1, end - i - 1);
            if (code.empty() || code.size() % 2 ||
                !std::all_of(code.begin(), code.end(), [](char d) { return (d >= '0' && d <= '9') || (lower(d) >= 'a' && lower(d) <= 'f'); }))
                return false;
            out += raw.substr(i, end - i + 1);
            i = end;
        } else out += c;
    }
    return true;
}

// A name inside the files of the disc: it cannot leave the folder.
bool discName(std::string_view name) {
    if (name.empty() || name.front() == '/' || name.back() == '/' || name.find("..") != std::string_view::npos ||
        name.find("//") != std::string_view::npos)
        return false;
    return std::all_of(name.begin(), name.end(), [](char c) {
        return (c >= '0' && c <= '9') || (lower(c) >= 'a' && lower(c) <= 'z') || c == '_' || c == '.' || c == '/' || c == '-';
    });
}

struct Address { std::string_view file; bool message = false; uint32_t at = 0, length = 0; };
std::optional<Address> parse(std::string_view text) {
    const size_t mark = text.find_first_of("#@");
    if (mark == std::string_view::npos || !discName(text.substr(0, mark))) return std::nullopt;
    Address a{text.substr(0, mark), text[mark] == '#'};
    const auto rest = text.substr(mark + 1);
    if (a.message) {
        const auto index = number(rest, 10);
        if (!index) return std::nullopt;
        a.at = *index;
        return a;
    }
    const size_t plus = rest.find('+');
    const auto hex = [](std::string_view s) { return s.starts_with("0x") ? number(s.substr(2), 16) : std::nullopt; };
    const auto at = plus == std::string_view::npos ? std::nullopt : hex(rest.substr(0, plus));
    const auto length = at ? hex(rest.substr(plus + 1)) : std::nullopt;
    if (!length || !*length) return std::nullopt;
    a.at = *at;
    a.length = *length;
    return a;
}

std::optional<std::string> bytesIn(const std::string& file, const Address& a) {
    if (!a.message) {
        if (a.at > file.size() || a.length > file.size() - a.at) return std::nullopt;
        return file.substr(a.at, a.length);
    }
    const auto word = [&](size_t at) { // little-endian; the caller checked the size
        uint32_t v = 0;
        for (size_t i = 4; i--;) v = v << 8 | uint8_t(file[at + i]);
        return v;
    };
    if (file.size() < 4) return std::nullopt;
    const uint32_t count = word(0);
    if (count > (file.size() - 4) / 4 || a.at >= count) return std::nullopt;
    // Up to the next message or the end of the file, with the zeros that align it.
    const size_t first = 4 + size_t(count) * 4, start = word(4 + size_t(a.at) * 4);
    const size_t end = a.at + 1 < count ? word(8 + size_t(a.at) * 4) : file.size();
    if (start < first || end <= start || end > file.size()) return std::nullopt;
    return file.substr(start, end - start);
}

std::string u8(const fs::path& path) {
    const auto name = path.u8string();
    return {name.begin(), name.end()};
}

// The pack in a folder, or why it is refused.
std::optional<LanguagePack> readPack(const fs::path& dir, std::string& why) {
    const auto text = readFile(dir / "idioma.toml", kMaxManifest);
    if (!text) { why = "sem idioma.toml, ou ele nao pode ser lido"; return std::nullopt; }
    const auto values = readToml(*text);
    const auto value = [&](const char* key) {
        const auto it = values.find(key);
        return it == values.end() ? std::string() : it->second;
    };
    const auto format = number(value("formato"), 10);
    if (!format || !*format) { why = "idioma.toml sem o formato do pacote"; return std::nullopt; }
    if (*format > uint32_t(kPackFormat)) { why = "feito para uma versao mais nova do programa"; return std::nullopt; }
    if (value("jogo") != kGameEdition) { why = "feito para outra edicao do jogo"; return std::nullopt; }
    const auto language = languageOf(value("idioma"));
    if (!language || *language == Language::English) { why = "idioma desconhecido"; return std::nullopt; }
    if (!same(u8(dir.filename()), languageInfo(*language).tag)) { why = "a pasta nao tem o nome do idioma"; return std::nullopt; }
    std::error_code ec;
    if (!fs::is_regular_file(dir / "textos.tsv", ec)) { why = "sem textos.tsv"; return std::nullopt; }
    return LanguagePack{*language, value("versao"), value("revisado") == "true", dir};
}

} // namespace

const std::vector<LanguageInfo>& languages() {
    static const std::vector<LanguageInfo> all = {
        {Language::English, "en", L"inglês", L"English", L"English"},
        {Language::Portuguese, "pt-BR", L"português do Brasil", L"Brazilian Portuguese", L"Português (Brasil)"},
        {Language::Spanish, "es", L"espanhol", L"Spanish", L"Español"},
        {Language::French, "fr", L"francês", L"French", L"Français"},
        {Language::Russian, "ru", L"russo", L"Russian", L"Русский"},
        {Language::Japanese, "ja", L"japonês", L"Japanese", L"日本語"},
        {Language::Chinese, "zh-CN", L"chinês simplificado", L"Simplified Chinese", L"简体中文"},
    };
    return all;
}
const LanguageInfo& languageInfo(Language language) { return languages()[size_t(language)]; }
std::optional<Language> languageOf(std::string_view tag) {
    for (const auto& l : languages()) if (same(l.tag, tag)) return l.language;
    return std::nullopt;
}

LanguagePacks LanguagePacks::discover(const fs::path& folder) {
    LanguagePacks out;
    try {
        std::error_code ec;
        for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code kind;
            if (!it->is_directory(kind)) continue;
            std::string why;
            if (auto pack = readPack(it->path(), why)) out.usable.push_back(std::move(*pack));
            else if (out.problems.size() < kMaxProblems) out.problems.push_back("pacote de idioma " + u8(it->path().filename()) + ": " + why);
        }
        std::sort(out.usable.begin(), out.usable.end(), [](const auto& a, const auto& b) { return a.language < b.language; });
        // Two names that differ only in case, where the file system has both.
        out.usable.erase(std::unique(out.usable.begin(), out.usable.end(), [](const auto& a, const auto& b) { return a.language == b.language; }),
                         out.usable.end());
    } catch (const std::exception& e) {
        out.problems.push_back(std::string("pacotes de idioma: ") + e.what());
    }
    return out;
}

const LanguagePack* LanguagePacks::find(Language language) const {
    for (const auto& pack : usable) if (pack.language == language) return &pack;
    return nullptr;
}

LanguageTexts LanguageTexts::load(const LanguagePack& pack, const fs::path& gameFiles) {
    LanguageTexts out;
    const auto problem = [&](std::string what) {
        if (out.problems.size() < kMaxProblems) out.problems.push_back("textos.tsv: " + std::move(what));
    };
    try {
        const auto file = readFile(pack.dir / "textos.tsv", kMaxTexts);
        if (!file) { problem("nao pode ser lido"); return out; }
        std::map<std::string, std::optional<std::string>, std::less<>> discFiles; // each one read once
        std::unordered_set<std::string> seen;
        std::string_view rest = *file;
        if (rest.starts_with("\xef\xbb\xbf")) rest.remove_prefix(3);
        for (size_t row = 1; !rest.empty(); ++row) {
            const size_t end = std::min(rest.find('\n'), rest.size());
            std::string_view line = rest.substr(0, end);
            rest.remove_prefix(std::min(end + 1, rest.size()));
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            if (line.empty() || line.front() == '#') continue;
            const auto refuse = [&](const char* why) {
                ++out.refused;
                problem("linha " + std::to_string(row) + ": " + why);
            };
            const size_t a = line.find('\t'), b = a == std::string_view::npos ? a : line.find('\t', a + 1);
            if (b == std::string_view::npos) { refuse("nao tem endereco, soma e texto"); continue; }
            const auto where = line.substr(0, a), sum = line.substr(a + 1, b - a - 1);
            const auto address = parse(where);
            if (!address) { refuse("endereco invalido"); continue; }
            std::string text;
            if (!readText(line.substr(b + 1), text)) { refuse("texto invalido"); continue; }
            auto disc = discFiles.find(address->file);
            if (disc == discFiles.end())
                disc = discFiles.emplace(address->file, readFile(gameFiles / fs::path(address->file), kMaxGameFile)).first;
            const auto original = disc->second ? bytesIn(*disc->second, *address) : std::nullopt;
            if (!original) { refuse("o disco nao tem esta mensagem"); continue; }
            if (!same(messageChecksum(*original), sum)) { refuse("a mensagem do disco e outra"); continue; }
            if (!seen.emplace(where).second) { refuse("endereco repetido"); continue; }
            out.texts.push_back({std::string(where), std::move(text)});
        }
    } catch (const std::exception& e) {
        out.texts.clear(); // all or nothing: a half-read file is not a translation
        problem(e.what());
    }
    return out;
}

std::optional<std::string> messageBytes(const fs::path& gameFiles, std::string_view address) {
    const auto a = parse(address);
    if (!a) return std::nullopt;
    const auto file = readFile(gameFiles / fs::path(a->file), kMaxGameFile);
    return file ? bytesIn(*file, *a) : std::nullopt;
}

std::string messageChecksum(std::string_view bytes) {
    char out[9];
    std::snprintf(out, sizeof out, "%08x", crc32({reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()}));
    return out;
}

std::string languageLine(Language chosen, const LanguagePack* pack, const LanguageTexts& texts) {
    if (chosen == Language::English) return "en";
    const std::string tag = languageInfo(chosen).tag;
    if (!pack) return "en, porque nao ha pacote que sirva para " + tag;
    const std::string counts = std::to_string(texts.texts.size()) + " textos aceitos, " + std::to_string(texts.refused) + " recusados";
    if (texts.texts.empty()) return "en, porque o pacote de " + tag + " nao serve (" + counts + ")";
    return tag + " (pacote " + (pack->version.empty() ? "sem versao" : pack->version) + ", " +
           (pack->reviewed ? "" : "nao ") + "revisado por falante nativo, " + counts + "); esta versao ainda mostra o jogo em ingles";
}

} // namespace ib::native
