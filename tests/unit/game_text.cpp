// SPDX-License-Identifier: MIT
// IB17-L2: the letters, the messages and their size in another language, with an invented disc and invented texts.
// Without a pack nothing changes; with one, only its messages and the letters that the disc does not have.
#include "ib/game_text.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace ib::native;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; }
}
void write(const fs::path& file, const std::string& bytes) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary | std::ios::trunc) << bytes;
}
std::string word(uint32_t v) {
    std::string s;
    for (int i = 0; i < 4; ++i) s += char(v >> 8 * i);
    return s;
}
uint32_t wordAt(const std::string& s, size_t at) {
    return uint32_t(uint8_t(s[at]) | uint8_t(s[at + 1]) << 8 | uint8_t(s[at + 2]) << 16) | uint32_t(uint8_t(s[at + 3])) << 24;
}
std::string text(const std::vector<uint8_t>& bytes) { return {bytes.begin(), bytes.end()}; }
std::string hex(std::string_view digits) {
    std::string s;
    for (size_t i = 0; i + 1 < digits.size(); i += 2) s += char(std::stoi(std::string(digits.substr(i, 2)), nullptr, 16));
    return s;
}

constexpr size_t kPage = 32800, kFont = 48 + 11 * kPage;
// A font with the size and the head of the one on the disc, and no letter of it.
std::string font() {
    std::string s = word(11);
    for (uint32_t i = 0; i < 11; ++i) s += word(uint32_t(48 + i * kPage));
    s.resize(kFont);
    for (size_t i = 48; i < s.size(); ++i) s[i] = char(i * 31 >> 3);
    return s;
}
std::map<uint32_t, LetterShape> shapes(uint32_t from, size_t count) {
    std::map<uint32_t, LetterShape> out;
    for (size_t i = 0; i < count; ++i) {
        auto& s = out[from + uint32_t(i)];
        s.fill(0);
        for (size_t t = 100; t < 300; ++t) s[t] = uint8_t(1 + (t * 7 + i) % 15);
    }
    return out;
}
std::string shapeFile(const std::map<uint32_t, LetterShape>& all) {
    std::string s = "IBLETRAS" + word(uint32_t(all.size()));
    for (const auto& [code, shape] : all) {
        s += word(code);
        for (size_t t = 0; t < shape.size(); t += 2) s += char(shape[t] | shape[t + 1] << 4);
    }
    return s;
}
std::string encoded(const std::string& s, uint8_t end = 0x80) {
    std::string why;
    const auto letters = GameLetters::build(font(), {}, {});
    const auto out = encodeText(s, *letters, end, why);
    check(out.has_value(), "encodes: " + s + " (" + why + ")");
    return out.value_or("");
}
// A message with the stretches that it calls with 0x8d in their places.
std::string expanded(std::string_view message, const std::vector<std::string>& fixed) {
    std::string out;
    for (size_t at = 0; at < message.size();) {
        const auto c = uint8_t(message[at]);
        if (c == 0x8d) {
            const size_t n = uint8_t(message[at + 1]);
            if (n >= fixed.size() || fixed[n].empty()) return "no stretch " + std::to_string(n);
            out += fixed[n].substr(0, fixed[n].size() - 1);
            at += 2;
            continue;
        }
        const size_t size = c < 0x80 || c == 0x86 ? (c < 0x80 ? 2 : 3) : 1;
        out += message.substr(at, size);
        at += size;
        if (c == 0x80 || c == 0x8b) break;
    }
    return out;
}

void testEncode() {
    check(encoded("AZ az09") == hex("000b002400000025003e0001000a80"), "the letters of the disc");
    check(encoded("A\n{86101a}{8c}b", 0x8b) == hex("000b8286101a8c00268b"), "line breaks, codes and the other end");
    check(encoded("{8e1000}") == hex("8e100080"), "0x8e takes the two bytes present in the USA message banks");
    const auto letters = GameLetters::build(font(), {}, {});
    for (const char* bad : {"{80}", "{8b}", "{8d00}", "{8610}", "{91}", "a{86}", "\xc3\xa9"}) {
        std::string why;
        check(!encodeText(bad, *letters, 0x80, why) && !why.empty(), std::string("refused: ") + bad);
    }
    check(messageLength(hex("000b82000c80") + "x") == 6 && !messageLength(hex("000b")) && !messageLength(hex("91")) && !messageLength(hex("8610")), "the end of a message");
}

void testMeasure() {
    const auto size = [](const std::string& s, const std::vector<std::string>& fixed = {}, size_t inserted = 0) { return measureText(encoded(s), fixed, inserted); };
    auto e = size("abcd\nab\nabc");
    check(e.width == 120 && e.height == 76 && e.lines == 3 && e.letters == 9, "30 each letter and 38 each line");
    e = size("{86101a}abcd\nabcdef");
    check(e.width == 96 && e.height == 26 && e.lines == 2, "0x86 gives both");
    e = size("{86101a}{8f}abcd");
    check(e.width == 60, "0x8f is half of 30, also after 0x86");
    e = size("{85c8c8}abcd");
    check(e.width == 120, "0x85 draws larger letters at the same step, as the game does");
    e = size("ab{8c}c", {}, 5);
    check(e.width == 240 && e.letters == 8 && e.inserted == 1, "a stretch that the game puts in");
    e = measureText(hex("000b8d01000c80"), {hex("8b"), hex("0025002500258b")});
    check(e.width == 150 && e.letters == 5, "a stretch of the file");
    e = measureText(hex("000b8d0980"), {});
    check(e.letters == 1, "a stretch that is not there ends the message");
    std::string many;
    for (int i = 0; i < 230; ++i) many += i % 20 == 19 ? "a\n" : "a";
    check(size(many).letters == 230 && size(many.substr(0, 126) + "{84}" + many.substr(126)).letters < kLettersAtOnce, "0x84 starts to count again");
}

void testLetters() {
    const std::string disc = font();
    check(!GameLetters::build(disc.substr(1), {}, {}) && !GameLetters::build("", {}, {}), "another font is refused");
    const auto none = GameLetters::build(disc, shapes(0x4e00, 3), {{'a', 9}, {'?', 1}});
    check(none && !none->changed() && none->file() == disc, "the letters of the disc: the same bytes");
    const auto symbols = GameLetters::build(disc, {}, {{0x3008, 1}, {0x3009, 1}, {0x25cf, 1},
                                                        {0x2660, 1}, {0x2663, 1}, {0x2665, 1}, {0x2666, 1}});
    using Cell = std::array<uint8_t, 2>;
    check(symbols && !symbols->changed() && symbols->cell(0x3008) == Cell{1, 119} &&
          symbols->cell(0x3009) == Cell{1, 120} && symbols->cell(0x25cf) == Cell{7, 23} &&
          symbols->cell(0x2660) == Cell{7, 70} && symbols->cell(0x2663) == Cell{7, 71} &&
          symbols->cell(0x2665) == Cell{7, 72} && symbols->cell(0x2666) == Cell{7, 73},
          "brackets, list marker and suits use the disc cells in their original order");

    // Each page of the disc has room before a new one is made, and all the new cells are different.
    const auto all = shapes(0x4e00, 1800);
    std::map<uint32_t, size_t> used;
    for (const auto& [code, shape] : all) used[code] = 1 + code % 5;
    const auto letters = GameLetters::build(disc, all, used);
    check(letters && letters->added() == 1800 && letters->pages() > 11 && letters->pages() <= 16, "1800 ideographs");
    if (!letters) return;
    std::set<std::array<uint8_t, 2>> cells;
    for (const auto& [code, shape] : all) cells.insert(letters->cell(code).value_or(std::array<uint8_t, 2>{0, 0}));
    check(cells.size() == 1800 && !cells.contains({0, 11}) && !cells.contains({2, 127}) && !cells.contains({9, 41}), "never on a letter of the English");
    const std::string file = letters->file();
    const size_t first = wordAt(file, 4);
    check(file.size() <= 0x70000 && wordAt(file, 0) == letters->pages() && file.size() == first + 11 * kPage + (letters->pages() - 11) * 18464, "the space that the game keeps for it");
    // Page 0, up to the katakana: byte for byte the one on the disc.
    check(file.compare(first, 32, disc, 48, 32) == 0 && letters->cell('A') == std::array<uint8_t, 2>{0, 11}, "the head of the first page");
    const auto few = GameLetters::build(disc, all, {{0x4e00, 1}});
    std::string changed = few->file();
    size_t different = 0, outside = 0;
    for (size_t i = 0; i < disc.size(); ++i) if (changed[i] != disc[i]) { ++different; outside += i < 48 + 10 * kPage; }
    check(few->cell(0x4e00) == std::array<uint8_t, 2>{10, 2} && changed.size() == disc.size() && different && different <= 256 && !outside, "one letter changes one cell of the last page");

    // Latin: the letter of the disc under a mark of the pack. Without the mark there is no letter.
    const auto marks = shapes(0x301, 1);
    const auto accents = GameLetters::build(disc, marks, {{0xe9, 1}, {0xc9, 1}, {0xbf, 1}});
    check(accents && accents->cell(0xe9) && !accents->cell(0xc9) && accents->cell(0xbf), "e with its mark, no capital one, and the sign made of ?");

    const std::string kept = shapeFile(all);
    check(readLetterShapes(kept) == all, "letras.bin");
    check(!readLetterShapes(kept.substr(0, kept.size() - 1)) && !readLetterShapes("IBLETRAS") && !readLetterShapes("outro") && !readLetterShapes("IBLETRAS" + word(0xffffffffu)), "a broken letras.bin");
}

// The files that a pack changes, on an invented disc.
void testFiles(const fs::path& root) {
    const fs::path disc = root / "files", dir = root / "fr";
    const auto message = [](const std::string& s, uint8_t end = 0x80) { std::string m = encoded(s, end); m.resize((m.size() + 3) / 4 * 4); return m; };
    const std::string names = writeMessages({message("one", 0x8b), message("two", 0x8b)}), notices = writeMessages({message("Locked."), message("Take {8c}?")});
    const std::string strings = word(2) + word(12) + word(uint32_t(12 + names.size())) + names + notices;
    write(disc / "AMAZON/HREG.NTE", font());
    constexpr size_t compiledSlots[][2] = {
        {0x8fa50, 0x18}, {0x8fa68, 0x1c}, {0x8fa84, 0x18}, {0x8fa9c, 0x1c},
        {0x91b80, 4}, {0x91b84, 4}, {0x91b88, 4}, {0x91b8c, 4}, {0x91b90, 8}, {0x91b98, 8},
        {0x91ba0, 12}, {0x91bac, 12}, {0x91bb8, 8}, {0x91bc0, 8}, {0x91bc8, 8},
    };
    std::string boot(0x91bd0, '\0');
    for (size_t i = 0; i < std::size(compiledSlots); ++i) {
        const std::string original = "O" + std::to_string(i);
        std::copy(original.begin(), original.end(), boot.begin() + std::ptrdiff_t(compiledSlots[i][0]));
    }
    write(disc / "1ST_READ.BIN", boot);
    write(disc / "AMAZON/ME_HREG.MEB", strings);
    write(disc / "AMAZON/MJ_HREG.MEB", strings);
    const std::string screens = writeMessages({message("first"), message("second"), message("third")});
    write(disc / "HB/ME_HB.MEB", screens);
    write(disc / "HB/HB_WMES.MEB", screens);
    const auto block = [](const char* tag, const std::string& bytes) { return tag + word(uint32_t(bytes.size())) + bytes; };
    const std::string before = block("CMCK", "commands") + block("POF0", "1234") + block("CMCK", writeMessages({message("ja")})) + block("POF0", "");
    write(disc / "HB/SCENE.EVE", before + block("CMCK", writeMessages({message("Hello."), message("Bye.")})) + block("POF0", std::string(12, '\0')));

    const LanguagePack pack{Language::French, "1", true, dir};
    fs::create_directories(dir);
    check(TranslatedFiles::make(pack, {}, disc).files.empty(), "a pack without texts: nothing changes, the font neither");

    LanguageTexts texts;
    // All 15 fixed strings in the compiled image are checksum-bound and stay in their own slots.
    const auto label = [](size_t i) { return i < 4 ? "T" + std::to_string(i) : std::string("T") + char('A' + i); };
    std::string rows;
    for (size_t i = 0; i < std::size(compiledSlots); ++i) {
        char address[64];
        std::snprintf(address, sizeof address, "1ST_READ.BIN@0x%zx+0x%zx", compiledSlots[i][0], compiledSlots[i][1]);
        rows += std::string(address) + "\t" + messageChecksum(std::string_view(boot).substr(compiledSlots[i][0], compiledSlots[i][1])) +
                "\t" + label(i) + "\n";
    }
    write(dir / "textos.tsv", rows);
    const auto loaded = LanguageTexts::load(pack, disc);
    auto fixedResult = TranslatedFiles::make(pack, loaded, disc);
    const std::string bootTranslated = text(fixedResult.files["1ST_READ.BIN"]);
    bool allSlots = loaded.texts.size() == std::size(compiledSlots) && !loaded.refused && fixedResult.shown == std::size(compiledSlots) &&
                    !fixedResult.refused;
    for (size_t i = 0; allSlots && i < std::size(compiledSlots); ++i) {
        const std::string replacement = label(i);
        const size_t at = compiledSlots[i][0], length = compiledSlots[i][1];
        allSlots = bootTranslated.substr(at, replacement.size()) == replacement && bootTranslated[at + replacement.size()] == '\0' &&
                   std::all_of(bootTranslated.begin() + std::ptrdiff_t(at + replacement.size() + 1),
                               bootTranslated.begin() + std::ptrdiff_t(at + length), [](char c) { return c == '\0'; });
    }
    check(allSlots, "all fixed compiled strings are replaced within their reserved slots");
    check(TranslatedFiles::make(pack, {}, disc).files.empty(), "without the pack, the compiled English string is unchanged");
    LanguageTexts unsafe;
    unsafe.texts = {{"1ST_READ.BIN@0x8fa4e+0x2", "zz"}};
    const auto rejected = TranslatedFiles::make(pack, unsafe, disc);
    check(rejected.files.empty() && rejected.refused == 1, "compiled addresses outside the known strings cannot patch code");
    unsafe.texts = {{"1ST_READ.BIN@0x91b80+0x4", "q"}, {"1ST_READ.BIN@0x91b84+0x4", "A1"},
                    {"1ST_READ.BIN@0x8fa50+0x18", "ABC!"}, {"1ST_READ.BIN@0x91b88+0x4", " "},
                    {"1ST_READ.BIN@0x91b8c+0x4", "ABCD"}};
    const auto invisible = TranslatedFiles::make(pack, unsafe, disc);
    check(invisible.files.empty() && invisible.refused == 5, "undrawable or unterminated labels keep the original bytes");

    texts.texts = {{"HB/ME_HB.MEB#1", "deux"}};
    auto made = TranslatedFiles::make(pack, texts, disc);
    check(made.files.size() == 1 && made.shown == 1 && !made.refused && !made.letters, "letters of the disc: only the file of the message");
    const std::string one = text(made.files["HB/ME_HB.MEB"]);
    const auto messages = readMessages(one);
    check(messages && messages->size() == 3 && (*messages)[0] == message("first") && (*messages)[1] == message("deux") && (*messages)[2] == message("third"), "the others are the ones of the disc");

    write(dir / "letras.bin", shapeFile(shapes(0x4e00, 40)));
    texts.texts = {{"HB/SCENE.EVE#0", "\xe4\xb8\x80"}, {"AMAZON/HREG.MEB#1.0", "x"}, {"AMAZON/ME_HREG.MEB#1.0", "Ferme."}, {"AMAZON/ME_HREG.MEB#1.1", "sans"}, {"HB/ME_HB.MEB#0", "\xe9\xbe\x8d"}};
    made = TranslatedFiles::make(pack, texts, disc);
    check(made.shown == 2 && made.refused == 3 && made.letters == 1 && made.files.contains("AMAZON/HREG.NTE") && !made.files.contains("HB/ME_HB.MEB"), "a letter without a drawing, a stretch left out and a file that is not there stay in English");
    check(std::none_of(made.problems.begin(), made.problems.end(), [](const auto& p) { return p.find("sans") != std::string::npos; }), "no text in the log");
    const std::string scene = text(made.files["HB/SCENE.EVE"]);
    const auto table = messageTable(scene, "HB/SCENE.EVE", std::nullopt);
    const auto lines = table ? readMessages(std::string_view(scene).substr(table->at, table->size)) : std::nullopt;
    check(scene.starts_with(before) && scene.size() % 32 == 0 && lines && lines->size() == 2 && (*lines)[0].substr(0, 3) == hex("0a0280") && (*lines)[1] == message("Bye."), "the subtitles of a scene");
    const std::string both = text(made.files["AMAZON/ME_HREG.MEB"]);
    const auto second = messageTable(both, "AMAZON/ME_HREG.MEB", 1), firstOne = messageTable(both, "AMAZON/ME_HREG.MEB", 0);
    check(second && firstOne && both.substr(firstOne->at, firstOne->size) == names && both.substr(second->at, second->size) == writeMessages({message("Ferme."), message("Take {8c}?")}), "one section of the common texts");

    // A file with less room than its texts need: what repeats goes in once, where the game finds it.
    const std::string phrase = "the haunted house is closed ";
    const std::string half = phrase + phrase + phrase;
    texts.texts = {{"HB/HB_WMES.MEB#0", half + "a " + half + "b"}, {"HB/HB_WMES.MEB#1", phrase + "c " + half + half + "d"}, {"HB/HB_WMES.MEB#2", "{86101a}" + half + half + "e " + phrase}};
    made = TranslatedFiles::make(pack, texts, disc);
    const std::string packed = text(made.files["HB/HB_WMES.MEB"]);
    const auto short_ = readMessages(packed);
    check(made.shown == 3 && made.shared && !packed.empty() && packed.size() <= messageFileLimit("HB/HB_WMES.MEB") && short_ && short_->size() == 3, "a file that had to shrink");
    const auto fixed = fixedStretches(packed, "HB/HB_WMES.MEB");
    if (short_) for (size_t i = 0; i < short_->size(); ++i) {
        const auto whole = encoded(texts.texts[i].text);
        check(expanded((*short_)[i], fixed) == whole, "the text comes back whole " + std::to_string(i));
        const auto a = measureText((*short_)[i], fixed), b = measureText(whole, {});
        check(a.width == b.width && a.lines == b.lines && a.letters == b.letters, "and has the same size " + std::to_string(i));
    }
    std::string noise;
    for (int i = 0; i < 200; ++i) noise += char('a' + (i * i * 7 + i / 3) % 26);
    texts.texts = {{"HB/HB_WMES.MEB#0", noise}, {"HB/HB_WMES.MEB#1", std::string(noise.rbegin(), noise.rend())}, {"HB/HB_WMES.MEB#2", noise.substr(50) + noise.substr(0, 50)}};
    made = TranslatedFiles::make(pack, texts, disc);
    check(made.files.empty() && !made.shown && made.refused == 3 && made.problems.size() == 1, "one that does not fit stays in English");
    texts.texts = {{"HB/HB_WMES.MEB#0", std::string(225, 'a')}};
    check(TranslatedFiles::make(pack, texts, disc).files.empty(), "more letters than the game draws");

    write(disc / "AMAZON/HREG.NTE", "outra");
    texts.texts = {{"HB/ME_HB.MEB#1", "deux"}};
    made = TranslatedFiles::make(pack, texts, disc);
    check(made.files.empty() && made.refused == 1, "a font that is not the one known");
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const fs::path root = argv[1];
    fs::remove_all(root);
    testEncode();
    testMeasure();
    testLetters();
    testFiles(root);
    fs::remove_all(root);
    if (!failures) std::cout << "game text ok\n";
    return failures ? 1 : 0;
}
