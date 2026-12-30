// SPDX-License-Identifier: MIT
// IB17.0: the choices an installation records when it goes over another one.
#include "builder_core.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using ib::builder::Request;
using ib::builder::installationFor;
using ib::native::Edition;
using ib::native::Installation;

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const fs::path folder = argv[1];
    fs::create_directories(folder);
    const fs::path file = folder / "instalacao.toml";
    fs::remove(file); // of the last run of this test
    int failures = 0;
    auto check = [&](const Request& r, const Installation& expected, const char* what) {
        if (installationFor(r, folder) == expected) return;
        std::cerr << "FAIL: " << what << '\n';
        ++failures;
    };
    auto installed = [&](const std::string& text) { std::ofstream(file, std::ios::trunc) << text; };
    Request nothing, remastered, original, portable;
    remastered.edition = Request::Edition::Remastered;
    original.edition = Request::Edition::Original;
    portable.saves = Request::Saves::Install;

    check(nothing, {false, Edition::Original}, "a new installation is Original, saves in the game folder");
    check(remastered, {false, Edition::Remastered}, "a new Remastered installation");
    installed("saves = \"documentos\"\n"); // as 0.15.0 wrote it
    check(nothing, {true, Edition::Original}, "an older installation becomes Original and keeps its saves");
    check(remastered, {true, Edition::Remastered}, "changing the edition keeps the saves");
    installed(Installation{true, Edition::Remastered}.text());
    check(nothing, {true, Edition::Remastered}, "updating keeps the edition");
    check(portable, {false, Edition::Remastered}, "changing the saves keeps the edition");
    check(original, {true, Edition::Original}, "back to Original keeps the saves");

    // IB17-L0: the packs of the kit and of the installation, and the language written in the player's settings.
    using ib::native::Language;
    const auto expect = [&](bool ok, const char* what) { if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; } };
    const fs::path kit = folder / "kit", game = folder / "jogo", stage = folder / "pacote";
    for (const auto& f : {kit, game, stage}) { fs::remove_all(f); fs::create_directories(f); }
    const auto pack = [](const fs::path& where, const std::string& tag, const std::string& version, const std::string& disc = "T46001N V1.002") {
        fs::create_directories(where / tag);
        std::ofstream(where / tag / "idioma.toml") << "formato = 1\nidioma = \"" << tag << "\"\njogo = \"" << disc << "\"\nversao = \"" << version << "\"\n";
        std::ofstream(where / tag / "textos.tsv") << "# inventado\n";
        std::ofstream(where / tag / "letras.bin") << "inventado";
        std::ofstream(where / tag / "LICENCA-LETRAS.txt") << "inventada";
        std::ofstream(where / tag / "rascunho.txt") << "fica na pasta de quem traduz";
    };
    expect(ib::builder::languagePacksFor(kit, game).empty(), "no packs: English only");
    std::vector<std::string> lines;
    const auto log = [&](const std::string& l) { lines.push_back(l); };
    ib::builder::copyLanguagePacks(kit, stage, log);
    expect(lines.empty() && fs::is_empty(stage), "a kit without packs changes nothing in the package");
    pack(kit / "mods-padrao", "fr", "2");
    pack(kit / "mods-padrao", "es", "2", "OUTRO");
    pack(game / "idiomas", "fr", "1");
    pack(game / "idiomas", "pt-BR", "1");
    const auto packs = ib::builder::languagePacksFor(kit, game);
    expect(packs.size() == 2 && packs[0].language == Language::Portuguese && packs[1].language == Language::French && packs[1].version == "2",
           "the kit's pack comes before the installed one");
    const auto defaultPacks = packs;
    expect(ib::builder::defaultGameLanguage(0x0416, defaultPacks) == Language::Portuguese,
           "a new install follows Windows Portuguese when that pack is available");
    expect(ib::builder::defaultGameLanguage(0x0c0a, defaultPacks) == Language::English,
           "without Windows Spanish's pack, a new install stays in English");
    expect(ib::builder::defaultGameLanguage(0x0411, defaultPacks) == Language::English,
           "an unsupported Windows language stays in English");
    const std::vector<ib::native::LanguagePack> allLanguages = {
        {Language::Portuguese, "test", false, {}}, {Language::Spanish, "test", false, {}},
        {Language::French, "test", false, {}}, {Language::Russian, "test", false, {}},
        {Language::Japanese, "test", false, {}}, {Language::Chinese, "test", false, {}},
    };
    for (const auto& [windows, language] : std::vector<std::pair<uint16_t, Language>>{
             {0x0416, Language::Portuguese}, {0x0c0a, Language::Spanish}, {0x040c, Language::French},
             {0x0419, Language::Russian}, {0x0411, Language::Japanese}, {0x0804, Language::Chinese}})
        expect(ib::builder::defaultGameLanguage(windows, allLanguages) == language, "a supported Windows language selects its pack");
    expect(ib::builder::installGameLanguage(std::nullopt, false, 0x0416, defaultPacks) == Language::Portuguese &&
               !ib::builder::installGameLanguage(std::nullopt, true, 0x040c, defaultPacks) &&
               ib::builder::installGameLanguage(Language::French, true, 0x0416, allLanguages) == Language::French,
           "new installs follow Windows when possible; updates keep the installed choice");
    ib::builder::copyLanguagePacks(kit, stage, log);
    expect(fs::exists(stage / "idiomas" / "fr" / "textos.tsv") && fs::exists(stage / "idiomas" / "fr" / "letras.bin") &&
               fs::exists(stage / "idiomas" / "fr" / "LICENCA-LETRAS.txt") && !fs::exists(stage / "idiomas" / "fr" / "rascunho.txt") && !fs::exists(stage / "idiomas" / "es"),
           "only the files of a usable pack go into the package");
    expect(lines.size() == 2 && lines[0].starts_with("warning: ") && lines[1] == "language pack: fr (not reviewed by a native speaker)", "and the log says so");

    const auto settings = [&] { std::ifstream in(game / "configuracoes.toml", std::ios::binary); return std::string(std::istreambuf_iterator<char>(in), {}); };
    expect(ib::builder::chooseLanguage(game, Language::French) && settings() == "[idioma]\njogo = \"fr\"\n", "a new installation gets only that value");
    std::ofstream(game / "configuracoes.toml", std::ios::binary | std::ios::trunc) << "# meu\n[audio]\nvolume = 40\n[idioma]\njogo = \"en\"\n";
    expect(ib::builder::chooseLanguage(game, Language::Chinese) && settings() == "# meu\n[audio]\nvolume = 40\n[idioma]\njogo = \"zh-CN\"\n",
           "over the player's settings, one line changes");
    expect(!fs::exists(game / "configuracoes.toml.new") && !ib::builder::chooseLanguage(folder / "nao existe", Language::French), "nothing is left behind; a failure is told");
    for (const auto& f : {kit, game, stage}) fs::remove_all(f);
    if (!failures) std::cout << "builder choices ok\n";
    return failures ? 1 : 0;
}
