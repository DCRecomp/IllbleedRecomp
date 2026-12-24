// SPDX-License-Identifier: MIT
#pragma once
// What a played session went through (IB16.2), watched while its recording is
// played again: the sectors of each disc file, the routines of the game that
// ran, the scenes, the native services and the end of the game. Watching reads
// the machine and never changes it, so the replay stays the same game.
//
// The end of the game is told by two signals that do not use each other:
//   the disc:   the file with the names was read whole, and the music of the
//               credits was read almost to its end (measured: 96.1% is what the
//               game reads of it when the credits run to their end);
//   the memory: the scene of the credits was running when it reached its last state.
#include "ib/port/file_disc.hpp"
#include "ib/port/port.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ib::boot {

class HybridMachine;

struct Coverage {
    struct File {
        uint32_t sectors = 0;
        std::vector<std::pair<uint32_t, uint32_t>> read; // first and last sector of each part, in order
        uint32_t seen() const;
        void add(const File& other);
    };
    struct Scene { std::string name; uint64_t fields = 0; };
    // The field in which each signal of the end appeared (0: it did not) and which ending it was.
    struct End { uint64_t disc = 0, memory = 0; char which = 0; bool both() const { return disc && memory; } };

    uint64_t fields = 0;
    std::map<std::string, File> files;     // every file of the disc
    std::map<uint32_t, bool> routines;     // every known routine by address: whether it ran
    std::map<uint32_t, Scene> scenes;      // every scene of the game's table
    std::map<uint32_t, uint64_t> services; // accesses of the compiled code to each native service
    End end;

    // The union: what was seen in either. `end` is of one session, so both() stays true only if one had both.
    void add(const Coverage& other);
    std::string text() const;
    static Coverage parse(std::string_view text); // throws when it is not a complete text()
};

// The routines of a compiled image, from its own code: what can be reached from its start and from
// every pointer to the beginning of a routine, and what that code calls. A call through a table
// that the image does not hold is not found, so the list is close to the real one, not equal.
std::vector<uint32_t> findRoutines(const uint16_t* words, uint32_t count, uint32_t base);

// USA edition (own disassembly; docs/relatorios/IB16-RELATORIO.md, IB16.2).
struct SceneTable {
    static constexpr uint32_t kIndex = 0x8c1a41ec;      // scene that is running
    static constexpr uint32_t kTable = 0x8c0a9df0;      // 0x44 bytes each, the first word points to its name
    static constexpr uint32_t kCount = 39, kEntry = 0x44;
    static constexpr uint32_t kCredits = 36;
    static constexpr uint32_t kCreditsState = 0x8c16ecd4; // byte, valid while the credits are the scene
    static constexpr uint8_t kCreditsOver = 7;            // the last name is gone; it waits for a button
};

// The watcher of one session: the machine reads its disc through it, and it looks at the machine after each field.
class CoverageRecorder final : public port::DiscSource {
public:
    explicit CoverageRecorder(port::DiscSource& disc);
    void attach(HybridMachine& m); // once, before the first field
    void field(const HybridMachine& m);
    Coverage result(const HybridMachine& m) const;

    std::vector<port::DiscTrack> tracks() const override { return disc_.tracks(); }
    port::SectorRead read(uint32_t fad, uint32_t count, std::span<uint8_t> out) override;
    std::string describe() const override { return disc_.describe(); }

private:
    struct Seen { uint32_t fad = 0, count = 0; std::vector<bool> read; uint32_t total = 0; };
    const Seen* find(const std::string& path) const;
    port::DiscSource& disc_;
    port::DiscIndex index_;
    std::vector<Seen> seen_; // as index_.files
    struct Credits { const Seen* names; const Seen* music; char which; };
    std::vector<Credits> credits_;
    uint64_t fields_ = 0;
    std::vector<uint64_t> scenes_;
    Coverage::End end_;
};

} // namespace ib::boot
