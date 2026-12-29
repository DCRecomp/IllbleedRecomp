// SPDX-License-Identifier: MIT
#pragma once
// A recorded play session (IB16.0): what the game received from outside and a
// digest of its state in every field, enough to play it again and to say where
// a second run stops being the same game. One text file, only ever appended to:
//
//   ILLBLEED-GRAVACAO 1
//   versao 0.16.0          the program that recorded it
//   relogio N              console clock at power-on, seconds since 1950-01-01
//   tempo B I              processor cycles per block and per idle pass
//   disco X  flash X  cartao X   CRC-32 of the disc's identity and of the starting saves
//   jogo
//   l T X                  only when the game was in another language (IB17-L2): it, and the
//                          CRC-32 of the files with its texts; without this line, English
//   i P BBBB XX YY LL RR   controller state from poll P on (written when it changes)
//   e F P DDDDDDDD...      fields up to F and polls up to P, one digest per field
//   s F X                  the memory card was written after field F
//   m F text               a mark made by the player
//   c F P X X reason text  end: fields, polls, CRC-32 of the final card and flash
//
// A file without the "c" line is an interrupted session: it is valid up to its
// last complete "e" line. No game data is stored.
#include "ib/port/port.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

namespace ib::port {

struct SessionHeader {
    std::string version;
    uint32_t clock = 0;
    unsigned blockCycles = 0, idleCycles = 0;
    uint32_t disc = 0, flash = 0, card = 0;
    std::string language{}; // empty: the texts of the disc
    uint32_t texts = 0;     // FileTreeDisc::replacedIdentity()
    bool operator==(const SessionHeader&) const = default;
};

// How a session ended: the window was closed, the game asked to leave, or an error stopped it.
enum class SessionEnd { Closed, GameExit, Error };

struct Session {
    static constexpr unsigned kFieldsPerLine = 60;
    struct Input { uint64_t poll = 0; PadState state; bool operator==(const Input&) const = default; };
    struct Save { uint64_t field = 0; uint32_t card = 0; bool operator==(const Save&) const = default; };
    struct Mark { uint64_t field = 0; std::string text; bool operator==(const Mark&) const = default; };
    struct End {
        uint64_t fields = 0, polls = 0;
        uint32_t card = 0, flash = 0;
        SessionEnd reason = SessionEnd::Closed;
        std::string text;
    };
    SessionHeader header;
    std::vector<Input> inputs;
    std::vector<uint32_t> digests; // of fields 1, 2, 3...
    uint64_t polls = 0;            // polls up to the last digest
    std::vector<Save> saves;
    std::vector<Mark> marks;
    std::optional<End> end;        // none: interrupted
    bool torn = false;             // the last line was incomplete and was left out
};

// Throws std::runtime_error with the line of the first thing that is not a valid recording.
Session readSession(const std::filesystem::path& file);

class SessionWriter {
public:
    // Creates the file; an existing one is never touched (throws). Every function throws when
    // the disk does not take the data: a recording that silently stopped would be worthless.
    SessionWriter(const std::filesystem::path& file, const SessionHeader& header);
    void poll(const PadState& state);
    void field(uint32_t digest);
    void save(uint32_t card);
    void mark(const std::string& text);
    void end(SessionEnd reason, uint32_t card, uint32_t flash, const std::string& text = {});
    uint64_t fields() const { return fields_; }
    uint64_t polls() const { return polls_; }

private:
    void states();
    void write();
    std::ofstream out_;
    std::string text_, digests_; // since the last write, and of the current "e" line
    uint64_t fields_ = 0, polls_ = 0;
    PadState last_{};
    bool ended_ = false;
};

// A player made of a text file, for the tests. "press POLL BBBB" and "stick POLL YYXX" (hexadecimal) hold from that
// poll on; "end POLL" is where the player is done; "capture", "every" and "max N" belong to other tools; # is a comment.
struct InputRoute {
    std::vector<Session::Input> inputs;
    uint64_t end = 0; // 0: never
    PadState at(uint64_t poll) const;
};
// Throws std::runtime_error with the word that is not part of a route.
InputRoute readRoute(const std::filesystem::path& file);

} // namespace ib::port
