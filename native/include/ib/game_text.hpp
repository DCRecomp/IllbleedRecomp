// SPDX-License-Identifier: MIT
#pragma once
// The messages of the game in another language (IB17-L2): the letters, the bytes of a message, its size on the screen
// and the files of the disc with the messages of a pack in them. docs/relatorios/IB17-L1-MAPA.md has where each fact
// about the formats comes from. Everything works on the bytes of the player's own disc; nothing here has a text or a
// drawing of the game. The changed files exist only in memory.
#include "ib/language_packs.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ib::native {

// USA boot file offsets and capacities, including the terminator. Only the first four use the camera font.
inline constexpr std::pair<size_t, size_t> kCompiledTextSlots[] = {
    {0x8fa50, 0x18}, {0x8fa68, 0x1c}, {0x8fa84, 0x18}, {0x8fa9c, 0x1c},
    {0x91b80, 4}, {0x91b84, 4}, {0x91b88, 4}, {0x91b8c, 4}, {0x91b90, 8}, {0x91b98, 8},
    {0x91ba0, 12}, {0x91bac, 12}, {0x91bb8, 8}, {0x91bc0, 8}, {0x91bc8, 8},
};

// A message is a sequence of letters (page of the font, cell) and codes from 0x80 on, up to 0x80 or 0x8b.
// The length with the end code, or 0 when it is not one: an unknown code, or no end.
size_t messageLength(std::string_view bytes);

// The messages of a table {count, offsets, messages}, each one up to the next, with the zeros that align it.
std::optional<std::vector<std::string_view>> readMessages(std::string_view table);
std::string writeMessages(const std::vector<std::string>& messages);

// The part of a file with the table that an address names.
//   FILE.MEB        one table, or one for each section (HREG)
//   FILE.EVE        the table of the English subtitles, the third block of the file
struct MessageTable { size_t at = 0, size = 0; };
std::optional<MessageTable> messageTable(std::string_view file, std::string_view name, std::optional<uint32_t> section);

// The stretches that a message of this file calls with 0x8d and a number, found as the game finds them.
std::vector<std::string> fixedStretches(std::string_view file, std::string_view name);

// letras.bin of a pack: the letters that the game does not have, drawn from a free font by tools/idiomas/fazer_letras.py.
// "IBLETRAS", count, and for each letter its code and 16x32 texels of 4 bits (first texel in the low half): 0 is
// transparent, and from 1 (black, the outline) to 15 (white). Marks for the Latin letters have the code of the combining mark; with
// kCapitalMark, the one for capitals.
inline constexpr uint32_t kCapitalMark = 0x80000000u;
using LetterShape = std::array<uint8_t, 16 * 32>;
std::optional<std::map<uint32_t, LetterShape>> readLetterShapes(std::string_view file);

// The font of the game with the letters that a pack needs. A letter that the disc has is always the one on the disc.
// An accented Latin letter is the letter of the disc with a mark over it. The others go to the cells that no English
// message uses, and, when these end, to new pages.
class GameLetters {
public:
    // `font`: HREG.NTE. `used`: how many times each letter is in the texts; the most used come first.
    static std::optional<GameLetters> build(std::string_view font, const std::map<uint32_t, LetterShape>& shapes, const std::map<uint32_t, size_t>& used);
    std::optional<std::array<uint8_t, 2>> cell(uint32_t letter) const;
    bool changed() const { return !added_.empty(); }
    size_t added() const { return added_.size(); }
    size_t pages() const;
    std::string file() const; // the new HREG.NTE; without new letters, the same bytes
private:
    std::string font_;
    std::map<uint32_t, std::array<uint8_t, 2>> added_;
    std::map<uint32_t, LetterShape> drawn_;
};

// The letters of a text of a pack, with their counts: no codes, spaces and line breaks.
void countLetters(std::string_view text, std::map<uint32_t, size_t>& used);
// A text of a pack as bytes of the game, with `end` (0x80 or 0x8b); nothing, and why, when it cannot be.
std::optional<std::string> encodeText(std::string_view text, const GameLetters& letters, uint8_t end, std::string& why);

// The size of a message on the screen, as 0x8c01f6c6 (line) and 0x8c01f818 (drawing) of the game work it out.
// `fixed`: fixedStretches() of its file. `insertedLetters`: how long to take each stretch that the game puts
// in at 0x8c; which one it is only comes out in the game.
struct TextExtent {
    float width = 0;     // of the widest line, in pixels of a 640x480 screen
    float height = 0;    // from the first line to the last
    size_t lines = 0;
    size_t letters = 0;  // the most at one time: the game has 224
    size_t inserted = 0; // codes 0x8c
};
inline constexpr size_t kLettersAtOnce = 224;
inline constexpr size_t kInsertedBytes = 64; // of a stretch that the game puts in at 0x8c, with its end
TextExtent measureText(std::string_view message, const std::vector<std::string>& fixed, size_t insertedLetters = 0);

// The largest size that a file of messages can have: what the game reserves for it.
size_t messageFileLimit(std::string_view name);

// The files of the disc with the texts of a pack.
struct TranslatedFiles {
    std::map<std::string, std::vector<uint8_t>> files; // by their path on the disc; empty: the game stays in English
    size_t shown = 0, refused = 0;                     // messages
    size_t letters = 0, pages = 0, shared = 0;         // new letters, pages of the font, stretches shared to save space
    std::vector<std::string> problems;                 // the first ones, never with a text
    static TranslatedFiles make(const LanguagePack& pack, const LanguageTexts& texts, const std::filesystem::path& gameFiles);
};

} // namespace ib::native
