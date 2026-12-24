// SPDX-License-Identifier: MIT
#pragma once
// The recorded campaign (IB16.1): play sessions in a row, each one a --gravar
// folder that starts from the saves the previous one left. A campaign is a
// folder:
//
//   campanha.txt    the record, only ever appended to (below)
//   relatorio.txt   the last check, for people
//   cobertura.txt   what the campaign has seen of the game, and what it has not (IB16.2)
//   cobertura/      the same for each session, as the last good replay measured it
//   sessao_001/     gravacao.txt, inicio/ (saves at the start), fim/ (saves at the end)
//
//   ILLBLEED-CAMPANHA 1
//   criada DATE real|teste
//   aberta N DATE VERSION PROGRAM   session N was given to the game; PROGRAM is its SHA-256
//   selo N SHA256 PATH              each file of session N when it ended
//   fechada N DATE FILES            FILES seals above it: the session is in the campaign
//   vazia N DATE                    nothing was recorded; not part of the campaign
//   perdida N DATE reason           the recording cannot be read; not part of the campaign
//   conferida N DATE PROGRAM        the replay of session N was the same game
//
// The check trusts nothing it can work out: the files are the sealed ones, the
// first session starts from a new console and a blank card, each other one
// from a state the previous one proves, and every session is played again. The
// campaign is approved when one of its sessions also reached the end of the
// credits, by both signals of coverage.hpp.
#include "ib/port/session.hpp"
#include "ib/save_store.hpp"
#include "system/machine/session_run.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ib::app {

struct CampaignSession {
    enum class State { Open, Closed, Empty, Lost };
    unsigned number = 0;
    State state = State::Open;
    std::string opened, ended, version, program, reason;
    std::vector<std::pair<std::string, std::string>> seals; // path inside the session's folder, SHA-256
    std::string checked, checkedBy;                         // date and program of the last good replay
};

// What a session's recording says, for the list and the report.
struct SessionFacts {
    bool readable = false;
    std::string error;
    uint64_t fields = 0, saves = 0, marks = 0;
    uint64_t lastSave = 0; // its field; 0: none
    std::string end;       // how it ended, in Portuguese
};

class Campaign {
public:
    static constexpr const char* kFile = "campanha.txt";
    static constexpr const char* kReport = "relatorio.txt";
    static constexpr const char* kRecording = "gravacao.txt";
    static constexpr const char* kCoverage = "cobertura.txt";

    // Creates the folder of a new campaign. An existing campaign is never touched (throws).
    static Campaign create(const std::filesystem::path& folder, bool test);
    // Throws when the record is not valid. A last line cut by a power failure is left out.
    static Campaign open(const std::filesystem::path& folder);

    const std::filesystem::path& folder() const { return folder_; }
    bool test() const { return test_; }
    const std::string& created() const { return created_; }
    const std::vector<CampaignSession>& sessions() const { return sessions_; }
    std::filesystem::path sessionFolder(unsigned number) const;
    // The session handed to the game and not ended yet, if there is one.
    const CampaignSession* pending() const;

    struct Next {
        std::filesystem::path folder;
        std::string notice; // when the saves are not the newest ones, says which ones they are
    };
    // Prepares the next session with the saves of the last one. Throws when a session is still pending,
    // the previous one has no save this campaign can prove, or the disk is full.
    Next begin(const std::string& version, const std::string& program);
    // Ends the pending session from what is on the disk: also after a crash or a power failure.
    void finish();

    SessionFacts facts(const CampaignSession& s) const;
    // Files that are not the sealed ones, one text each; empty when all are.
    std::vector<std::string> altered(const CampaignSession& s) const;

    using Replay = std::function<boot::ReplayResult(const port::Session& session, const std::vector<uint8_t>& flash,
                                                    const std::vector<uint8_t>& card, const std::function<void(uint64_t field)>& progress)>;
    struct Check {
        std::string program;                 // SHA-256 of the program that replays
        unsigned workers = 3;                // sessions at a time
        bool onlyNew = false;                // leaves out what this program already checked
        const std::atomic<bool>* cancel = nullptr;
        std::function<void(uint64_t done, uint64_t of)> progress; // fields, from any worker
    };
    struct Verdict {
        struct Line { unsigned number = 0; bool ok = false; std::string text; };
        bool cancelled = false;
        std::vector<Line> sessions;        // in the campaign, in order
        std::vector<std::string> problems; // any of them fails the campaign
        std::vector<std::string> notes;
        uint64_t fields = 0;
        bool ok() const { return !cancelled && problems.empty() && !sessions.empty(); }
        std::optional<boot::Coverage> seen; // by all the sessions together; `end` is of the session that had it
        bool complete = false;              // the end of the game was seen, by both signals in the same session
        std::string headline(bool test) const;
    };
    Verdict verify(const Replay& replay, const Check& check);
    std::string report(const Verdict& v) const;
    void writeReport(const Verdict& v) const;

private:
    std::filesystem::path coverageFile(const CampaignSession& s) const;
    void append(const std::string& lines);
    void line(const std::string& text);
    CampaignSession& at(unsigned number);
    // The session before `number` that is in the campaign.
    const CampaignSession* before(unsigned number) const;
    std::filesystem::path folder_;
    std::string created_;
    bool test_ = false;
    std::vector<CampaignSession> sessions_;
};

// The console flash and the memory card of a saves folder (also used by the game).
native::SaveStore flashStoreIn(const std::filesystem::path& folder);
native::SaveStore cardStoreIn(const std::filesystem::path& folder);

std::string fileSha256(const std::filesystem::path& file);
// "1 h 02 min", "3 min 20 s" of play.
std::string playedTime(uint64_t fields);

} // namespace ib::app
