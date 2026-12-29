// SPDX-License-Identifier: MIT
// IB17-L0: language packs, with invented texts and invented files. A pack that is missing, broken, of another disc or
// for a newer program never throws, and what it cannot give stays in English.
#include "ib/language_packs.hpp"
#include "ib/toml_text.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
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
// A message file: count, offsets, messages.
std::string messageFile(const std::vector<std::string>& messages) {
    uint32_t at = 4 + 4 * uint32_t(messages.size());
    std::string head = word(uint32_t(messages.size())), body;
    for (const auto& m : messages) { head += word(at); body += m; at += uint32_t(m.size()); }
    return head + body;
}
const std::string kManifest = "formato = 1\nidioma = \"pt-BR\"\njogo = \"T46001N V1.002\"\nversao = \"0.1\"\n";
const std::vector<std::string> kMessages = {std::string("\x00\x01\x00\x02\x80\0\0\0", 8), std::string("\x00\x03\x80\0", 4), std::string("\x00\x04\x00\x05\x00\x06\x80\0", 8)};

void testLanguages() {
    check(languages().size() == 7 && languages()[0].language == Language::English, "seven languages, English first");
    for (size_t i = 0; i < languages().size(); ++i) {
        const auto& l = languages()[i];
        check(size_t(l.language) == i && &languageInfo(l.language) == &l && languageOf(l.tag) == l.language, std::string("its own place: ") + l.tag);
    }
    check(languageOf("PT-br") == Language::Portuguese && !languageOf("pt") && !languageOf("") && !languageOf("pt-BR "), "tags in any case, whole");
}

void testToml() {
    const std::string file = "# meu\r\n[tela]\r\nmodo = \"janela\" # assim\r\n\r\n[idioma]\r\n# comentario\r\njogo = \"en\"\r\n[outra]\r\njogo = 3\r\n";
    check(withTomlValue(file, "idioma", "jogo", "\"ja\"") ==
              "# meu\r\n[tela]\r\nmodo = \"janela\" # assim\r\n\r\n[idioma]\r\n# comentario\r\njogo = \"ja\"\r\n[outra]\r\njogo = 3\r\n",
          "one value changes, the rest stays byte for byte");
    check(withTomlValue("", "idioma", "jogo", "\"ja\"") == "[idioma]\njogo = \"ja\"\n", "an empty file");
    check(withTomlValue("[tela]\nmodo = 1", "idioma", "jogo", "2") == "[tela]\nmodo = 1\n\n[idioma]\njogo = 2\n", "a missing section goes to the end");
    check(withTomlValue("[idioma]\n[tela]\njogo = 1\n", "idioma", "jogo", "2") == "[idioma]\njogo = 2\n[tela]\njogo = 1\n", "a missing key goes under its section");
    check(withTomlValue("[a]\nx = 1\n", "", "y", "2") == "y = 2\n[a]\nx = 1\n", "a key without a section");
    const auto twice = withTomlValue("[a]\nx = 1\n[b]\n[a]\nx = 2\n", "a", "x", "3");
    check(readToml(twice).at("a/x") == "3", "a repeated key is read as written");
}

void testDiscover(const fs::path& root) {
    check(LanguagePacks::discover(root / "nada").usable.empty() && LanguagePacks::discover(root / "nada").problems.empty(), "no folder: English, nothing to say");
    const fs::path packs = root / "idiomas";
    const auto add = [&](const std::string& name, const std::string& manifest, bool texts = true) {
        write(packs / name / "idioma.toml", manifest);
        if (texts) write(packs / name / "textos.tsv", "");
    };
    const auto with = [](std::string text, const std::string& from, const std::string& to) { return text.replace(text.find(from), from.size(), to); };
    add("ja", with(kManifest, "pt-BR", "ja") + "revisado = true\n");
    add("PT-br", kManifest);
    add("es", with(with(kManifest, "pt-BR", "es"), "T46001N V1.002", "OUTRO V9"));
    add("fr", with(with(kManifest, "pt-BR", "fr"), "formato = 1", "formato = 2"));
    add("ru", with(kManifest, "pt-BR", "ru"), false);
    add("zh-CN", std::string("\0\xff\x01[[[=", 7));
    add("en", with(kManifest, "pt-BR", "en"));
    add("trocada", kManifest);
    add("xx", with(kManifest, "pt-BR", "xx"));
    add("grande", kManifest + std::string(70000, '#'));
    fs::create_directories(packs / "vazia");
    write(packs / "solto.txt", "x");
    const auto found = LanguagePacks::discover(packs);
    check(found.usable.size() == 2 && found.usable[0].language == Language::Portuguese && found.usable[1].language == Language::Japanese,
          "only the right ones, in the order of the languages");
    check(!found.usable[0].reviewed && found.usable[0].version == "0.1" && found.usable[1].reviewed, "a pack that does not say it was reviewed was not");
    check(found.find(Language::Japanese) && !found.find(Language::Spanish) && !found.find(Language::English), "found by language");
    const auto said = [&](const std::string& part) {
        return std::any_of(found.problems.begin(), found.problems.end(), [&](const auto& p) { return p.find(part) != std::string::npos; });
    };
    check(said("es: feito para outra edicao") && said("fr: feito para uma versao mais nova") && said("ru: sem textos.tsv"), "each refusal has its reason");
    check(found.problems.size() == 8, "no more than eight lines in the log");
}

void testTexts(const fs::path& root) {
    const fs::path disc = root / "disco", dir = root / "textos";
    write(disc / "PASTA" / "UM.MEB", messageFile(kMessages));
    write(disc / "PASTA" / "OUTRO.DAT", "abcdefgh");
    write(disc / "PASTA" / "RUIM.MEB", word(0xffffffff) + "abc");
    write(disc / "PASTA" / "TORTO.MEB", word(2) + word(4000) + word(12) + "abcd");
    const LanguagePack pack{Language::Portuguese, "0.1", false, dir};
    const auto sum = [&](const std::string& address) { return messageChecksum(messageBytes(disc, address).value_or("")); };
    const auto load = [&](const std::string& texts) { write(dir / "textos.tsv", texts); return LanguageTexts::load(pack, disc); };

    for (size_t i = 0; i < kMessages.size(); ++i)
        check(messageBytes(disc, "PASTA/UM.MEB#" + std::to_string(i)) == kMessages[i], "each message has its own bytes");
    check(messageBytes(disc, "PASTA/OUTRO.DAT@0x2+0x3") == "cde" && messageBytes(disc, "PASTA/OUTRO.DAT@0x0+0x8") == "abcdefgh", "a stretch of another file");
    check(messageChecksum("123456789") == "cbf43926", "the checksum is CRC-32");
    for (const char* bad : {"PASTA/UM.MEB#3", "PASTA/UM.MEB#", "PASTA/UM.MEB#-1", "PASTA/UM.MEB#0x1", "PASTA/UM.MEB#99999999999", "PASTA/UM.MEB", "#0", "",
                            "PASTA/NAO.MEB#0", "PASTA/RUIM.MEB#0", "PASTA/TORTO.MEB#0", "PASTA/TORTO.MEB#5", "PASTA#0", "PASTA/OUTRO.DAT@0x2+0x7",
                            "PASTA/OUTRO.DAT@0xffffffff+0x2", "PASTA/OUTRO.DAT@0x9+0x1", "PASTA/OUTRO.DAT@0x2+0x0", "PASTA/OUTRO.DAT@2+3", "PASTA/OUTRO.DAT@0x2",
                            "../disco/PASTA/UM.MEB#0", "/PASTA/UM.MEB#0", "PASTA/../PASTA/UM.MEB#0", "C:/x#0", "PASTA\\UM.MEB#0"})
        check(!messageBytes(disc, bad), std::string("no such message: ") + bad);

    const std::string first = "PASTA/UM.MEB#0\t" + sum("PASTA/UM.MEB#0") + "\t", second = "PASTA/UM.MEB#1\t" + sum("PASTA/UM.MEB#1") + "\t";
    const auto good = load("\xef\xbb\xbf# comentario\r\n\r\n" + first + "Olá, árvore\\nde {8a01}teste \\\\ fim\r\n" + second + "日本語 Привет");
    check(good.refused == 0 && good.problems.empty() && good.texts.size() == 2, "a good file, with BOM, comment and CRLF");
    check(good.texts.size() == 2 && good.texts[0].address == "PASTA/UM.MEB#0" && good.texts[0].text == "Olá, árvore\nde {8a01}teste \\ fim" &&
              good.texts[1].text == "日本語 Привет", "the texts, with their line breaks and codes");

    // One bad line loses that line only.
    for (const std::string& bad : {
             std::string("PASTA/UM.MEB#1\t00000000\ttexto"), std::string("PASTA/UM.MEB#7\t00000000\ttexto"), std::string("PASTA/UM.MEB#1 texto"),
             second, second + "a\tb", second + "a {8a", second + "a }", second + "{}", second + "{8}", second + "{zz}", second + "a\\", second + "a\\t",
             second + "\xff", second + "\xc3", second + "\xc0\xaf", second + "\xed\xa0\x80", second + "\xf4\x90\x80\x80", second + "\xe2\x82",
             second + std::string(9000, 'a'), std::string("../x#0\t00000000\ttexto"), first + "de novo", std::string("\0\0\0", 3)}) {
        const auto r = load(first + "bom\n" + bad + "\n" + "PASTA/UM.MEB#2\t" + sum("PASTA/UM.MEB#2") + "\ttambem\n");
        check(r.refused == 1 && r.texts.size() == 2 && r.problems.size() == 1 && r.problems[0].starts_with("textos.tsv: linha 2: "), "refused alone: " + bad.substr(0, 60));
    }
    std::string many;
    for (int i = 0; i < 100; ++i) many += "lixo\n";
    check(load(many).refused == 100 && load(many).problems.size() == 8, "a file of garbage: every line counted, eight in the log");
    check(load("").texts.empty() && load("").problems.empty(), "an empty file");

    // The disc of another player: another message in the same place.
    const std::string all = first + "bom\n" + second + "bom\n";
    check(load(all).texts.size() == 2, "both on this disc");
    auto other = kMessages;
    other[1][1] = '\x33';
    write(disc / "PASTA" / "UM.MEB", messageFile(other));
    check(load(all).texts.size() == 1 && load(all).refused == 1, "a changed message stays as it is on the disc");
    fs::remove_all(disc);
    check(load(all).texts.empty() && load(all).refused == 2, "without the files of the disc, nothing");
    fs::remove(dir / "textos.tsv");
    check(LanguageTexts::load(pack, disc).texts.empty() && !LanguageTexts::load(pack, disc).problems.empty(), "the file went away");
    fs::create_directories(dir / "textos.tsv");
    check(LanguageTexts::load(pack, disc).texts.empty(), "a folder in its place");
}

// IB17-L2: the subtitles of a scene, and a file of messages with sections.
void testOtherTables(const fs::path& root) {
    const fs::path disc = root / "files2";
    const std::string one = messageFile({kMessages[0], kMessages[1]}), two = messageFile({kMessages[2]});
    write(disc / "AMAZON/ME_HREG.MEB", word(2) + word(12) + word(uint32_t(12 + one.size())) + one + two);
    const auto block = [](const std::string& bytes) { return "CMCK" + word(uint32_t(bytes.size())) + bytes + "POF0" + word(0); };
    write(disc / "HB/A.EVE", block("commands") + block(messageFile({kMessages[1]})) + block(messageFile(kMessages)));
    check(messageBytes(disc, "AMAZON/ME_HREG.MEB#0.1") == kMessages[1] && messageBytes(disc, "AMAZON/ME_HREG.MEB#1.0") == kMessages[2], "a message of a section");
    check(messageBytes(disc, "HB/A.EVE#2") == kMessages[2], "the English subtitles are the third part");
    for (const char* bad : {"AMAZON/ME_HREG.MEB#0", "AMAZON/ME_HREG.MEB#2.0", "AMAZON/ME_HREG.MEB#1.1", "AMAZON/ME_HREG.MEB#1.", "AMAZON/ME_HREG.MEB#.1", "AMAZON/ME_HREG.MEB#1.0.0", "HB/A.EVE#3", "HB/A.EVE#0.0"})
        check(!messageBytes(disc, bad), std::string("no such message: ") + bad);
}

void testLine() {
    const LanguagePack pack{Language::French, "0.2", false, {}};
    check(languageLine(Language::English, nullptr, 0, 0) == "en", "English");
    check(languageLine(Language::French, nullptr, 0, 0).starts_with("en, porque nao ha pacote"), "no pack");
    check(languageLine(Language::French, &pack, 0, 3).starts_with("en, porque o pacote de fr nao serve"), "a pack with nothing for this disc");
    check(languageLine(Language::French, &pack, 1, 0).starts_with("fr (pacote 0.2, nao revisado por falante nativo, 1 textos aceitos"), "a pack");
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const fs::path root = argv[1];
    fs::remove_all(root);
    testLanguages();
    testToml();
    testDiscover(root);
    testTexts(root);
    testOtherTables(root);
    testLine();
    if (failures) return 1;
    fs::remove_all(root);
    std::cout << "language packs ok\n";
    return 0;
}
