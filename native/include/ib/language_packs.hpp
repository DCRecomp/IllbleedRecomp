// SPDX-License-Identifier: MIT
#pragma once
// Language packs (IB17-L): the game's messages in another language, in idiomas\<tag>\ next to Illbleed.exe.
// mods-padrao/README.md has the format. A pack never has a text of the game: each translation is found by
// the address of the message on the player's own disc and by the checksum of its bytes there. What does not match
// stays in English, and no pack, whatever is in it, keeps the game from opening: nothing here throws.
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ib::native {

enum class Language { English, Portuguese, Spanish, French, Russian, Japanese, Chinese };

struct LanguageInfo {
    Language language;
    const char* tag;     // in the files, in the folder of the pack and on the command line
    const wchar_t* pt;   // for the project's own screens
    const wchar_t* en;
    const wchar_t* own;  // as its speakers write it
};
// English first: the language of the disc, always there.
const std::vector<LanguageInfo>& languages();
const LanguageInfo& languageInfo(Language language);
std::optional<Language> languageOf(std::string_view tag); // any case

// The disc that this program is made from: a pack for another one is refused.
inline constexpr const char* kGameEdition = "T46001N V1.002";
inline constexpr int kPackFormat = 1;

struct LanguagePack {
    Language language = Language::English;
    std::string version;
    bool reviewed = false; // by a native speaker; a pack that does not say so counts as not reviewed
    std::filesystem::path dir;
};

struct LanguagePacks {
    std::vector<LanguagePack> usable;  // in the order of languages(), at most one of each, never English
    std::vector<std::string> problems; // why a folder was refused, one line each
    static LanguagePacks discover(const std::filesystem::path& folder);
    const LanguagePack* find(Language language) const;
};

struct TranslatedText {
    std::string address; // of the message on the disc
    std::string text;    // UTF-8, with line breaks as \n and the codes of the game as {hex}
};
struct LanguageTexts {
    std::vector<TranslatedText> texts; // the ones that match this disc
    size_t refused = 0;                // these messages stay in English
    std::vector<std::string> problems; // the first ones, with the line; never the text
    // `gameFiles`: data\files of the installation.
    static LanguageTexts load(const LanguagePack& pack, const std::filesystem::path& gameFiles);
};

// The bytes of a message, by its address in the files of the disc; nothing when there is no such message.
//   FOLDER/FILE.MEB#12         message 12 (from 0) of a message file: count, offsets and the messages
//   FOLDER/HREG.MEB#1.12       message 12 of section 1, in a file with more than one table
//   FOLDER/FILE.EVE#12         English subtitle 12 of an event
//   FOLDER/FILE@0x1a0+0x20     0x20 bytes at 0x1a0 of any other file
std::optional<std::string> messageBytes(const std::filesystem::path& gameFiles, std::string_view address);
// The checksum of a message in the pack: CRC-32 in eight hexadecimal digits.
std::string messageChecksum(std::string_view bytes);

// The language that the game starts in, in one line for the log and the reports. `shown` and `refused`: messages of the pack.
std::string languageLine(Language chosen, const LanguagePack* pack, size_t shown, size_t refused);

} // namespace ib::native
