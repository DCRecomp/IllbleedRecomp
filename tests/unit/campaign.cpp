// SPDX-License-Identifier: MIT
// IB16.1: the record of a campaign. Sessions made by hand (no disc) go through
// what can happen to one: closed, cut by a crash or a power failure, without a
// save, empty, unreadable. A changed file, a session that starts from other
// saves and a replay that differs must each fail the check, and say where.
// IB16.2: only a session with both signals of the end approves a campaign.
#include "campaign.hpp"
#include "ib/save_store.hpp"
#include "system/firmware/disc_boot.hpp"
#include "system/maple/vmu.hpp"

#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <string>
#include <tuple>
#include <vector>

namespace fs = std::filesystem;
using namespace ib::app;
using ib::port::SessionEnd;
using State = CampaignSession::State;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) { std::cerr << "FAILED: " << what << '\n'; ++failures; }
}
const std::string kProgram(64, 'a'), kOther(64, 'b');
const fs::path kRoot = "campaign-test";

std::string slurp(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
void spill(const fs::path& p, const std::string& s) { std::ofstream(p, std::ios::binary | std::ios::trunc) << s; }
void change(const fs::path& p, const std::string& a, const std::string& b) {
    std::string s = slurp(p);
    const size_t at = s.find(a);
    check(at != std::string::npos, p.string() + " has " + a);
    if (at != std::string::npos) spill(p, s.replace(at, a.size(), b));
}
std::string refusal(const std::function<void()>& f) {
    try { f(); } catch (const std::exception& e) { return e.what(); }
    return {};
}
bool says(const std::vector<std::string>& list, const std::string& text) {
    for (const auto& s : list) if (s.find(text) != std::string::npos) return true;
    return false;
}

enum class How { Closed, Cut, LostSave, NoRecording, HeaderOnly, Garbage };
struct Play {
    How how = How::Closed;
    int save = -1;         // value written to the card, or no save
    uint32_t clock = 2'400'000'000u;
    int startCard = -1;    // a card from outside instead of the one prepared
    uint64_t fields = 180;
};
// What the game does with a session's folder, without a game. The digests of a field are its number.
void play(const fs::path& folder, const Play& p) {
    if (p.how == How::NoRecording) return;
    auto flash = flashStoreIn(folder / "inicio").load().data;
    auto card = cardStoreIn(folder / "inicio").load().data;
    if (flash.empty()) flash = ib::legacy::makeDefaultFlash(p.clock, 0x0123456789abcdefull);
    if (card.empty()) card = ib::boot::VmuDevice::blank();
    if (p.startCard >= 0) card[5] = uint8_t(p.startCard);
    ib::legacy::stampSettings(flash, p.clock);
    for (const char* sub : {"inicio", "fim"}) {
        flashStoreIn(folder / sub).save(flash);
        cardStoreIn(folder / sub).save(card);
    }
    if (p.how == How::Garbage) { spill(folder / "gravacao.txt", "ILLBLEED-GRAVACAO 1\nnada disso\n"); return; }
    ib::port::SessionWriter out(folder / "gravacao.txt", {"0.16.1", p.clock, 10, 12000, 7, ib::native::crc32(flash), ib::native::crc32(card)});
    if (p.how == How::HeaderOnly) return;
    ib::port::PadState pad;
    for (uint64_t f = 1; f <= p.fields; ++f) {
        pad.buttons = uint16_t(f / 40);
        out.poll(pad);
        out.field(uint32_t(f));
        if (f == 120 && p.save >= 0) {
            card[9] = uint8_t(p.save);
            out.save(ib::native::crc32(card));
            if (p.how != How::LostSave) cardStoreIn(folder / "fim").save(card);
        }
    }
    if (p.how != How::Closed) return;
    flash[100] ^= 1; // the game changed a setting
    out.end(SessionEnd::Closed, ib::native::crc32(card), ib::native::crc32(flash));
    flashStoreIn(folder / "fim").save(flash);
}
// The length of a hand-made session says how it ended: 240 fields with both signals of the end of the game, 241 with
// only the one of the disc, 242 with only the one of the memory.
ib::boot::ReplayResult replay(const ib::port::Session& s, const std::vector<uint8_t>&, const std::vector<uint8_t>&,
                              const std::function<void(uint64_t)>& progress) {
    ib::boot::ReplayResult r;
    for (uint32_t d : s.digests) {
        if (d != r.fields + 1) { r.field = r.fields + 1; r.what = "another state"; return r; }
        if (++r.fields % 60 == 0) progress(r.fields);
    }
    r.same = true;
    ib::boot::Coverage seen;
    seen.fields = r.fields;
    seen.files["A/EVENT.EVE"] = {4, {{0, r.fields > 200 ? 3u : 1u}}};
    seen.files["A/NEVER.EVE"] = {2, {}};
    seen.routines = {{0x8c010000u, true}, {0x8c010020u, false}};
    if (r.fields == 240 || r.fields == 241) { seen.end.disc = 230; seen.end.which = 'A'; }
    if (r.fields == 240 || r.fields == 242) seen.end.memory = 235;
    r.coverage = seen;
    return r;
}
Campaign::Verdict verify(Campaign& c, bool onlyNew = false, const std::string& program = kProgram) {
    Campaign::Check how;
    how.program = program;
    how.onlyNew = onlyNew;
    return c.verify(replay, how);
}
Campaign::Verdict verify(const fs::path& folder) { auto c = Campaign::open(folder); return verify(c); }

void add(Campaign& c, const Play& p) { play(c.begin("0.16.1", kProgram).folder, p); c.finish(); }
fs::path fresh(const std::string& name) { fs::remove_all(kRoot / name); return kRoot / name; }
// Seals the last session again, as if the change had been there when it ended.
void reseal(const fs::path& folder) {
    std::string s = slurp(folder / "campanha.txt");
    const auto n = Campaign::open(folder).sessions().size();
    s.resize(s.find("selo " + std::to_string(n) + ' '));
    spill(folder / "campanha.txt", s);
    auto c = Campaign::open(folder);
    c.finish();
}
} // namespace

int main() {
    fs::remove_all(kRoot);
    const fs::path good = kRoot / "good";
    { // Every way a session can end, in one campaign.
        auto c = Campaign::create(good, false);
        check(!verify(c).ok(), "a campaign without sessions is not good");
        add(c, {How::Closed, 1});
        add(c, {How::Closed, -1, 2'400'010'000u});          // without a save
        add(c, {How::NoRecording});                         // the game did not open
        add(c, {How::Cut, 2, 2'400'020'000u});              // fell after a save
        add(c, {How::HeaderOnly});                          // fell while starting
        add(c, {How::Garbage});                             // the disk lost the recording
        add(c, {How::LostSave, 3, 2'400'030'000u});         // fell between the recording and the card file
        const auto next = c.begin("0.16.1", kProgram);
        check(!next.notice.empty(), "the save that did not reach the disk is told");
        check(cardStoreIn(next.folder / "inicio").load().data[9] == 2, "the next session starts from the save before it");
        check(!refusal([&] { c.begin("0.16.1", kProgram); }).empty(), "one session at a time");
        play(next.folder, {How::Closed, 4, 2'400'040'000u});
        check(says(verify(c).problems, "ainda não terminou"), "an open session fails the check");
        c.finish();
        const State expected[] = {State::Closed, State::Closed, State::Empty, State::Closed, State::Empty, State::Lost, State::Closed, State::Closed};
        bool states = c.sessions().size() == std::size(expected);
        for (size_t i = 0; states && i < std::size(expected); ++i) states = c.sessions()[i].state == expected[i];
        check(states, "how each session is kept");
        const auto f = c.facts(c.sessions()[0]);
        check(f.readable && f.fields == 180 && f.saves == 1 && f.lastSave == 120 && f.end == "janela fechada", "facts of a session");
        const auto v = verify(c);
        for (const auto& p : v.problems) std::cerr << "  " << p << '\n';
        check(v.ok() && v.sessions.size() == 5 && v.fields == 900, "the whole campaign is the same game");
        check(!v.complete && v.headline(false).rfind("REPRODUZIDA, MAS INCOMPLETA", 0) == 0, "and is not approved without the end of the game");
        check(says(v.notes, "sessão 8: começa do save anterior"), "the lost save is in the notes");
        check(says(v.notes, "sessão 4: foi interrompida") && says(v.notes, "sessão 3: nada foi gravado") && says(v.notes, "sessão 6: a gravação não pôde ser lida"), "the notes");
        c.writeReport(v);
        check(slurp(good / "relatorio.txt").find("Tempo gravado: 15 s em 5 sessões") != std::string::npos, "the report");
        // Kept: a second look only replays what is new, by this same program.
        auto again = Campaign::open(good);
        check(again.sessions()[0].checkedBy == kProgram && !again.test() && again.created() == c.created(), "the record is read back");
        int replays = 0;
        Campaign::Check how;
        how.program = kProgram;
        how.onlyNew = true;
        auto counting = [&](const auto& s, const auto& a, const auto& b, const auto& p) { ++replays; return replay(s, a, b, p); };
        check(again.verify(counting, how).ok() && replays == 0, "nothing is new");
        // What a session went through is part of its check: without its file, or with another one, it is played again.
        const auto kept = good / "cobertura";
        const std::string file = slurp(kept / "sessao_002.txt");
        auto lookAgain = [&](unsigned expected, const std::string& what) {
            replays = 0;
            check(again.verify(counting, how).ok() && replays == int(expected), what);
            check(slurp(kept / "sessao_002.txt") == file, what + ", and the file is right again");
        };
        fs::remove(kept / "sessao_002.txt");
        lookAgain(1, "a coverage file that is gone");
        change(kept / "sessao_002.txt", "A/EVENT.EVE", "A/EVENT.EVF");
        lookAgain(1, "a changed coverage file");
        spill(kept / "sessao_002.txt", file.substr(0, file.size() - 30));
        lookAgain(1, "a cut coverage file");
        spill(kept / "sessao_002.txt", slurp(kept / "sessao_004.txt"));
        lookAgain(1, "the coverage file of another session");
        replays = 0;
        how.program = kOther;
        how.workers = 1;
        check(again.verify(counting, how).ok() && replays == 5, "another program checks everything");
        std::atomic<bool> cancel{true};
        how.onlyNew = false;
        how.cancel = &cancel;
        check(again.verify(counting, how).cancelled, "the check can be stopped");
    }
    { // The record itself: a power failure cuts its last line at any byte.
        const std::string whole = slurp(good / "campanha.txt");
        for (size_t cut = whole.find('\n', whole.find("criada")) + 1; cut < whole.size(); cut += 7) {
            const auto folder = fresh("cut");
            fs::create_directories(folder);
            spill(folder / "campanha.txt", whole.substr(0, cut) + (cut % 2 ? std::string(9, '\0') : ""));
            const auto why = refusal([&] { Campaign::open(folder); });
            if (!why.empty()) { check(false, "cut at " + std::to_string(cut) + ": " + why); break; }
        }
        const auto folder = fresh("record");
        fs::create_directories(folder);
        for (const auto& [a, b] : std::vector<std::pair<std::string, std::string>>{
                 {"ILLBLEED-CAMPANHA 1", "ILLBLEED-CAMPANHA 2"}, {" real\n", " outra\n"}, {"aberta 2 ", "aberta 3 "}, {"selo 1 ", "selo 9 "}, {"selo 1 ", "sela 1 "}}) {
            spill(folder / "campanha.txt", whole);
            change(folder / "campanha.txt", a, b);
            check(!refusal([&] { Campaign::open(folder); }).empty(), "refused: " + b);
        }
        spill(folder / "campanha.txt", whole.substr(0, 12));
        check(!refusal([&] { Campaign::open(folder); }).empty(), "a record without its beginning is refused");
        check(!refusal([&] { Campaign::create(good, false); }).empty(), "a campaign is never created over another");
    }
    { // A power failure while the seals are written: the session is sealed again.
        const auto folder = fresh("sealing");
        auto c = Campaign::create(folder, true);
        add(c, {How::Closed, 1});
        std::string s = slurp(folder / "campanha.txt");
        s.resize(s.find("selo 1", s.find("selo 1") + 1) + 20);
        spill(folder / "campanha.txt", s);
        auto again = Campaign::open(folder);
        check(again.pending() != nullptr, "the session is open again");
        again.finish();
        const auto v = verify(folder);
        check(v.ok() && v.headline(true).rfind("TESTE REPRODUZIDO", 0) == 0, "sealed again, and a test is only a test");
    }
    // Changes after the end, each in its own copy.
    auto copy = [&](const std::string& name) {
        const auto folder = fresh(name);
        fs::copy(good, folder, fs::copy_options::recursive);
        return folder;
    };
    {
        const auto folder = copy("byte");
        change(folder / "sessao_002" / "gravacao.txt", " 80 80 ", " 80 81 ");
        const auto v = verify(folder);
        check(!v.ok() && v.headline(false) == "REPROVADA" && says(v.problems, "sessão 2: o arquivo gravacao.txt foi alterado"), "a changed recording");
        check(Campaign::open(folder).sessions()[1].checkedBy == kOther, "what was checked before stays in the record");
    }
    {
        const auto folder = copy("end");
        std::string s = slurp(folder / "sessao_001" / "gravacao.txt");
        spill(folder / "sessao_001" / "gravacao.txt", s.substr(0, s.rfind("c ")));
        const auto v = verify(folder);
        check(says(v.problems, "sessão 1: o arquivo gravacao.txt foi alterado"), "a recording whose end was cut later");
        check(says(v.problems, "sessão 2: não começa dos saves"), "and the next one no longer follows it");
    }
    {
        const auto folder = copy("missing");
        fs::remove_all(folder / "sessao_004");
        const auto v = verify(folder);
        check(says(v.problems, "a pasta da sessão 4 não existe mais"), "a session that is gone");
        spill(folder / "sessao_001" / "nota.txt", "x");
        fs::remove(folder / "sessao_001" / "fim" / "vmu_a1.sav");
        const auto w = verify(folder);
        check(says(w.problems, "nota.txt não estava lá") && says(w.problems, "falta o arquivo fim/vmu_a1.sav"), "files added and removed");
    }
    { // The chain: right seals, and saves that came from outside.
        const auto folder = fresh("chain");
        auto c = Campaign::create(folder, false);
        add(c, {How::Closed, 1});
        add(c, {How::Closed, 2, 2'400'010'000u, 77});
        check(says(verify(c).problems, "sessão 2: não começa dos saves que a sessão 1 deixou"), "a save from outside");
        const auto first = fresh("first");
        auto d = Campaign::create(first, false);
        add(d, {How::Closed, 1, 2'400'000'000u, 77});
        check(says(verify(d).problems, "é a primeira e não começa de um console novo"), "a first session with a save");
    }
    { // The replay: seals and saves right, another game.
        const auto folder = fresh("replay");
        auto c = Campaign::create(folder, false);
        add(c, {How::Closed, 1});
        add(c, {How::Closed, 2, 2'400'010'000u});
        change(folder / "sessao_002" / "gravacao.txt", "00000064", "00000065");
        reseal(folder);
        const auto v = verify(folder);
        check(v.problems.size() == 1 && says(v.problems, "sessão 2: a reprodução ficou diferente no campo 100"), "a replay that differs");
        check(v.sessions.size() == 2 && v.sessions[0].ok && !v.sessions[1].ok, "says which one");
        check(Campaign::open(folder).sessions()[1].checked.empty(), "and is not kept as checked");
    }
    { // The end of the game: both signals, in the same session.
        for (const auto& [name, lengths, signal] : std::vector<std::tuple<std::string, std::vector<uint64_t>, std::string>>{
                 {"disc", {241}, "a música dos créditos"}, {"memory", {242}, "a cena dos créditos"}, {"apart", {241, 242}, "a música dos créditos"}}) {
            const auto folder = fresh("end-" + name);
            auto c = Campaign::create(folder, false);
            uint32_t clock = 2'400'000'000u;
            for (uint64_t fields : lengths) { add(c, {How::Closed, 1, clock, -1, fields}); clock += 10000; }
            const auto v = verify(c);
            check(v.ok() && !v.complete && v.headline(false).rfind("REPRODUZIDA, MAS INCOMPLETA", 0) == 0, "one signal is not the end: " + name);
            check(says(v.notes, "sessão 1: só um dos dois sinais do fim do jogo apareceu (" + signal), "and the note says which one: " + name);
        }
        const auto folder = fresh("end");
        auto c = Campaign::create(folder, false);
        add(c, {How::Closed, 1});
        add(c, {How::Closed, 2, 2'400'010'000u, -1, 240});
        auto v = verify(c);
        check(v.ok() && v.complete && v.headline(false) == "APROVADA", "the end of the game approves the campaign");
        check(says(v.notes, "sessão 2: chegou ao fim do jogo aos 3 s, final A"), "says where and which one");
        check(v.headline(true).rfind("TESTE REPRODUZIDO", 0) == 0, "but never a test");
        c.writeReport(v);
        const auto text = slurp(folder / "relatorio.txt"), list = slurp(folder / "cobertura.txt");
        check(text.find("Resultado: APROVADA\n") != std::string::npos && text.find("fim do jogo: visto, final A") != std::string::npos &&
                  text.find("arquivos do disco lidos: 1 de 2") != std::string::npos, "the report has what was seen");
        check(list.find("A/NEVER.EVE") != std::string::npos && list.find("A/EVENT.EVE") == std::string::npos && list.find("8c010020") != std::string::npos &&
                  list.find("8c010000") == std::string::npos, "the list has what was never seen");
        // Kept: the next look, with the files only, says the same.
        auto again = Campaign::open(folder);
        check(verify(again, true).headline(false) == "APROVADA", "approved again without a replay");
        // A session that is not the recorded one brings nothing, not even the end.
        change(folder / "sessao_002" / "gravacao.txt", "00000064", "00000065");
        reseal(folder);
        v = verify(folder);
        check(!v.complete && v.headline(false) == "REPROVADA", "the end of another game is not the end");
    }
    { // The saves the next session needs are gone.
        const auto folder = copy("nosave");
        for (const char* sub : {"inicio", "fim"})
            for (const char* name : {"vmu_a1.sav", "vmu_a1.sav.bak"}) fs::remove(folder / "sessao_008" / sub / name);
        auto c = Campaign::open(folder);
        check(!refusal([&] { c.begin("0.16.1", kProgram); }).empty() && !c.pending(), "no session starts from saves nobody can prove");
    }
    check(playedTime(60) == "1 s" && playedTime(3600 * 10) == "10 min 00 s" && playedTime(60 * 3600 * 2) == "2 h 00 min", "times");
    if (failures) return 1;
    std::cout << "campaign ok\n";
    return 0;
}
