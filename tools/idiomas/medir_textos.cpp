// SPDX-License-Identifier: MIT
// Measures the messages of the game without opening it (IB17-L2), for who makes a language pack. mods-padrao/README.md
// says how to use it. It never prints a text, neither of the game nor of the pack.
//
//   ib-medir-textos enderecos DATA\FILES          each message: address, checksum and its size on the screen
//   ib-medir-textos medir DATA\FILES PACK         the messages of a pack that do not fit; exit code 1 when there is one
#include "ib/game_text.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>

namespace fs = std::filesystem;
using namespace ib::native;

namespace {

std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
std::vector<std::string> strings(std::string_view file, const std::optional<MessageTable>& table) {
    const auto found = table ? readMessages(file.substr(table->at, table->size)) : std::nullopt;
    return found ? std::vector<std::string>(found->begin(), found->end()) : std::vector<std::string>{};
}
// The Japanese subtitles, the second CMCK block: they show how much room the game gives to a scene that English leaves silent.
std::optional<MessageTable> japaneseOfEvent(std::string_view file) {
    int blocks = 0;
    for (size_t at = 0; at + 8 <= file.size();) {
        size_t size = 0;
        for (size_t i = 4; i--;) size = size << 8 | uint8_t(file[at + 4 + i]);
        if (size > file.size() - at - 8) break;
        if (file.substr(at, 4) == "CMCK" && ++blocks == 2) return MessageTable{at + 8, size};
        at += 8 + size;
    }
    return std::nullopt;
}

struct Section {
    std::string name;                  // the address, up to the number of the message
    std::string group;                 // the ones that share a limit: a screen, or all the scenes
    std::vector<std::string> messages; // as they are on the disc
};
struct Room { TextExtent most; };
using Rooms = std::map<std::string, Room>;

void grow(TextExtent& to, const TextExtent& by) {
    to.width = std::max(to.width, by.width);
    to.height = std::max(to.height, by.height);
    to.lines = std::max(to.lines, by.lines);
    to.letters = std::max(to.letters, by.letters);
}

struct Disc {
    std::vector<Section> sections;
    std::vector<std::string> names; // section 0 of HREG: what the game puts in other messages
    Rooms rooms;                    // the most that the original has, in both languages

    explicit Disc(const fs::path& files) {
        std::vector<fs::path> paths;
        for (const auto& f : fs::directory_iterator(files / "AMAZON")) paths.push_back(f.path().filename());
        std::sort(paths.begin(), paths.end());
        const std::string hreg = read(files / "AMAZON/ME_HREG.MEB");
        names = strings(hreg, messageTable(hreg, "ME_HREG.MEB", 0));
        for (const auto& path : paths) {
            const std::string name = path.string();
            const bool event = name.ends_with(".EVE");
            if (!event && !((name.starts_with("ME_") || name.starts_with("MC_")) && name.ends_with(".MEB"))) continue;
            const std::string bytes = read(files / "AMAZON" / path);
            const std::string other = name.starts_with("ME_") ? read(files / "AMAZON" / ("MJ_" + name.substr(3))) : std::string();
            const auto add = [&](std::optional<uint32_t> section) {
                auto messages = strings(bytes, messageTable(bytes, name, section));
                if (messages.empty()) return false;
                const std::string part = section ? std::to_string(*section) + "." : std::string();
                const std::string group = event ? "cenas" : name + (section ? "#" + part : "");
                auto& most = rooms[group].most;
                for (const auto& m : messages) grow(most, measureText(m, {}));
                const auto japanese = event ? strings(bytes, japaneseOfEvent(bytes)) : strings(other, messageTable(other, name, section));
                for (const auto& m : japanese) grow(most, measureText(m, {}));
                sections.push_back({"AMAZON/" + name + "#" + part, group, std::move(messages)});
                return true;
            };
            if (!add(std::nullopt)) for (uint32_t s = 0; add(s); ++s) {}
        }
    }
};

int addresses(const Disc& disc) {
    std::puts("# endereco\tsoma\tlargura\taltura\tlinhas\tletras\ttrechos do jogo");
    for (const auto& s : disc.sections) for (size_t i = 0; i < s.messages.size(); ++i) {
        const auto e = measureText(s.messages[i], {});
        std::printf("%s%zu\t%s\t%.0f\t%.0f\t%zu\t%zu\t%zu\n", s.name.c_str(), i, messageChecksum(s.messages[i]).c_str(), e.width, e.height, e.lines, e.letters, e.inserted);
    }
    std::puts("#\n# o maior de cada tela, em ingles ou em japones: largura, altura, linhas, letras");
    for (const auto& [group, room] : disc.rooms)
        std::printf("# %s\t%.0f\t%.0f\t%zu\t%zu\n", group.c_str(), room.most.width, room.most.height, room.most.lines, room.most.letters);
    return 0;
}

int measure(const Disc& disc, const fs::path& files, const fs::path& folder) {
    const LanguagePacks packs = LanguagePacks::discover(folder.parent_path());
    const LanguagePack* pack = nullptr;
    for (const auto& p : packs.usable) if (fs::equivalent(p.dir, folder)) pack = &p;
    if (!pack) {
        for (const auto& p : packs.problems) std::puts(p.c_str());
        std::puts("a pasta nao tem um pacote que sirva");
        return 1;
    }
    const auto texts = LanguageTexts::load(*pack, files);
    const auto made = TranslatedFiles::make(*pack, texts, files);
    for (const auto& p : texts.problems) std::puts(p.c_str());
    for (const auto& p : made.problems) std::puts(p.c_str());

    // What goes to the screen is in the files that were made, so that is what is measured.
    const auto bytesOf = [&](const std::string& path) {
        const auto it = made.files.find(path);
        return it == made.files.end() ? read(files / path) : std::string(it->second.begin(), it->second.end());
    };
    const std::string hreg = bytesOf("AMAZON/ME_HREG.MEB");
    const auto names = strings(hreg, messageTable(hreg, "ME_HREG.MEB", 0));
    size_t longest = 0; // of the names that the game puts in other messages, for the ones with a 0x8c
    for (size_t i = 0; i < std::min(names.size(), disc.names.size()); ++i) longest = std::max(longest, measureText(names[i], {}).letters);
    size_t large = 0, inserted = 0, measured = 0;
    for (const auto& s : disc.sections) {
        const size_t mark = s.name.find('#');
        const std::string path = s.name.substr(0, mark);
        if (!made.files.contains(path)) continue;
        const std::string bytes = bytesOf(path);
        const auto section = mark + 1 < s.name.size() ? std::optional(uint32_t(std::stoul(s.name.substr(mark + 1)))) : std::nullopt;
        const auto now = strings(bytes, messageTable(bytes, path, section));
        const auto fixed = fixedStretches(bytes, path);
        const auto& room = disc.rooms.at(s.group).most;
        for (size_t i = 0; i < std::min(now.size(), s.messages.size()); ++i) {
            if (now[i] == s.messages[i]) continue;
            ++measured;
            const auto e = measureText(now[i], fixed, longest);
            const auto say = [&](const char* what, double is, double most) {
                std::printf("%s%zu: %s %.0f, e cabem %.0f\n", s.name.c_str(), i, what, is, most);
                ++large;
            };
            if (e.inserted) ++inserted;
            const float wide = e.inserted ? 640 : room.width; // the original has no such name in its measure either
            if (e.width > wide) say("largura", e.width, wide);
            if (e.height > room.height) say("altura", e.height, room.height);
            if (e.letters > kLettersAtOnce) say("letras", float(e.letters), float(kLettersAtOnce));
        }
    }
    std::printf("%zu mensagens medidas, %zu nao cabem, %zu recusadas; %zu tem um trecho que o jogo poe na hora\n", measured, large, texts.refused + made.refused, inserted);
    std::printf("%zu letras novas, %zu paginas na fonte, %zu trechos repartidos\n", made.letters, made.pages, made.shared);
    for (const auto& [path, bytes] : made.files) if (path.ends_with(".MEB"))
        std::printf("%s: %zu bytes de %zu\n", path.c_str(), bytes.size(), messageFileLimit(path));
    return large || texts.refused || made.refused ? 1 : 0;
}

} // namespace

int main(int argc, char** argv) try {
    const std::string command = argc > 1 ? argv[1] : "";
    if (command == "enderecos" && argc == 3) return addresses(Disc(argv[2]));
    if (command == "medir" && argc == 4) return measure(Disc(argv[2]), argv[2], fs::absolute(argv[3]).lexically_normal());
    std::puts("uso: ib-medir-textos enderecos <data\\files>\n     ib-medir-textos medir <data\\files> <pasta do pacote>");
    return 2;
} catch (const std::exception& e) {
    std::fprintf(stderr, "nao deu para medir: %s\n", e.what());
    return 2;
}
