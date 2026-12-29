// SPDX-License-Identifier: MIT
#include "campaign.hpp"

#include "coverage_report.hpp"
#include "ib/save_store.hpp"
#include "system/firmware/disc_boot.hpp"
#include "system/maple/vmu.hpp"
#include "util/hash.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <future>
#include <iterator>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace fs = std::filesystem;
namespace ib::app {
namespace {
constexpr const char* kMagic = "ILLBLEED-CAMPANHA 1";
// Recordings grow about 2 MB per hour; the saves of a session take less than 1 MB.
constexpr uint64_t kFreeSpace = 200ull << 20;
constexpr uint64_t kConsoleId = 0x0123456789abcdefull; // of a new console, as the machine makes it

std::string today() {
    const std::time_t now = std::time(nullptr);
    std::tm t{};
#ifdef _WIN32
    localtime_s(&t, &now);
#else
    localtime_r(&now, &t);
#endif
    char text[32];
    std::strftime(text, sizeof text, "%Y-%m-%dT%H:%M:%S", &t);
    return text;
}
std::string shown(std::string date) { // 2026-12-24T10:00:00 -> 2026-12-24 10:00:00
    std::replace(date.begin(), date.end(), 'T', ' ');
    return date;
}
std::string oneWord(std::string s) {
    for (char& c : s) if (static_cast<unsigned char>(c) <= ' ') c = '_';
    return s.empty() ? "?" : s;
}
std::string oneLine(std::string s) {
    for (char& c : s) if (static_cast<unsigned char>(c) < ' ') c = ' ';
    return s;
}
std::string utf8(const fs::path& p) {
    const auto s = p.generic_u8string();
    return {s.begin(), s.end()};
}
std::string number3(unsigned n) {
    char text[16];
    std::snprintf(text, sizeof text, "%03u", n);
    return text;
}
// "sessão N", for texts.
std::string named(unsigned n) { return "sessão " + std::to_string(n); }

struct Words {
    std::string_view rest;
    std::string word() {
        const size_t stop = rest.find(' ');
        std::string w(rest.substr(0, stop));
        rest = stop == std::string_view::npos ? std::string_view{} : rest.substr(stop + 1);
        if (w.empty()) throw std::runtime_error("falta um valor");
        return w;
    }
    unsigned count() {
        const auto w = word();
        unsigned v = 0;
        const auto [end, error] = std::from_chars(w.data(), w.data() + w.size(), v);
        if (error != std::errc{} || end != w.data() + w.size()) throw std::runtime_error("número inválido: " + w);
        return v;
    }
    std::string sha() {
        const auto w = word();
        if (w.size() != 64 || w.find_first_not_of("0123456789abcdef") != std::string::npos) throw std::runtime_error("SHA-256 inválido");
        return w;
    }
    void done() const { if (!rest.empty()) throw std::runtime_error("texto a mais na linha"); }
};

// The generations of a saves folder, the newest first. Unreadable ones are left out.
std::vector<std::vector<uint8_t>> generations(const native::SaveStore& store) {
    std::vector<std::vector<uint8_t>> out;
    for (const auto& file : {store.current(), store.backup()}) {
        std::ifstream in(file, std::ios::binary);
        const std::vector<uint8_t> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        std::vector<uint8_t> data;
        std::string why;
        if (store.decode(raw, data, why)) out.push_back(std::move(data));
    }
    return out;
}

// The states a recording proves at its end, the newest first: the next session may start from any
// of them. A session that was cut can only lose the last write, never bring one that is not here.
std::vector<uint32_t> provenCards(const port::Session& s) {
    std::vector<uint32_t> out;
    if (s.end) out.push_back(s.end->card);
    for (auto i = s.saves.rbegin(); i != s.saves.rend() && out.size() < 3; ++i) out.push_back(i->card);
    if (s.saves.size() < 2) out.push_back(s.header.card);
    return out;
}
std::vector<uint32_t> provenFlashes(const port::Session& s) {
    std::vector<uint32_t> out;
    if (s.end) out.push_back(s.end->flash);
    out.push_back(s.header.flash);
    return out;
}
bool has(const std::vector<uint32_t>& list, uint32_t v) { return std::find(list.begin(), list.end(), v) != list.end(); }

// The first image, newest first, that the recording proves.
struct Proven { std::vector<uint8_t> data; bool newest = false; };
std::optional<Proven> proven(const std::vector<uint32_t>& states, std::vector<std::vector<uint8_t>> images) {
    for (uint32_t state : states)
        for (auto& image : images)
            if (native::crc32(image) == state) return Proven{std::move(image), state == states.front()};
    return std::nullopt;
}
std::vector<std::vector<uint8_t>> imagesOf(const native::SaveStore& end, const native::SaveStore& start) {
    auto out = generations(end);
    for (auto& g : generations(start)) out.push_back(std::move(g));
    return out;
}
} // namespace

native::SaveStore flashStoreIn(const fs::path& folder) { return {folder, "flash", 0x48534c46 /* FLSH */, 128 * 1024}; }
native::SaveStore cardStoreIn(const fs::path& folder) { return {folder, "vmu_a1", 0x31554d56 /* VMU1 */, boot::VmuDevice::kSize}; }

std::string fileSha256(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error("não foi possível ler " + utf8(file));
    bs::util::Sha256 hash;
    std::vector<char> part(1 << 20);
    while (in) {
        in.read(part.data(), std::streamsize(part.size()));
        hash.update(part.data(), size_t(in.gcount()));
    }
    if (in.bad()) throw std::runtime_error("não foi possível ler " + utf8(file));
    return hash.hexdigest();
}

namespace {
// The replay says in English what is different; the owner's report is in Portuguese. A text not listed stays as it is.
std::string inPortuguese(const std::string& text) {
    static const std::pair<const char*, const char*> kTexts[] = {
        {"the state of the game is not the recorded one", "o estado do jogo não é o gravado"},
        {"the memory card is not the recorded one", "o cartão de memória não é o gravado"},
        {"the card was saved here, and not in the recording", "houve um save que não está na gravação"},
        {"the recording saved the card here", "a gravação tem aqui um save que não aconteceu"},
        {"the number of controller reads is not the recorded one", "o número de leituras do controle não é o gravado"},
        {"the final memory card is not the recorded one", "o cartão de memória do fim não é o gravado"},
        {"the final flash is not the recorded one", "as configurações do fim não são as gravadas"},
        {"the game asked to leave", "o jogo pediu para sair"},
        {"the starting saves are not the ones of this recording", "os saves do começo não são os desta gravação"},
        {"the starting card is missing", "falta o cartão de memória do começo"},
        {"the recording was made with another disc", "a gravação foi feita com outro disco"},
    };
    for (const auto& [english, portuguese] : kTexts) if (text == english) return portuguese;
    const auto starts = [&](std::string_view with) { return text.compare(0, with.size(), with) == 0; };
    if (starts("the recording needs the language pack ")) return "a gravação precisa do pacote de idioma " + text.substr(38);
    if (starts("the recording was made with another version of the language pack ")) return "a gravação foi feita com outra versão do pacote de idioma " + text.substr(65);
    if (starts("the game stopped: ")) return "o jogo parou: " + text.substr(18);
    if (starts("the recorded end did not happen: ")) return "o fim gravado não aconteceu: " + text.substr(33);
    return text;
}
} // namespace

std::string playedTime(uint64_t fields) {
    const uint64_t seconds = uint64_t(double(fields) * 1.001 / 60.0);
    char text[48];
    if (seconds >= 3600) std::snprintf(text, sizeof text, "%llu h %02llu min", (unsigned long long)(seconds / 3600), (unsigned long long)(seconds / 60 % 60));
    else if (seconds >= 60) std::snprintf(text, sizeof text, "%llu min %02llu s", (unsigned long long)(seconds / 60), (unsigned long long)(seconds % 60));
    else std::snprintf(text, sizeof text, "%llu s", (unsigned long long)seconds);
    return text;
}

// ---- The record ----

Campaign Campaign::create(const fs::path& folder, bool test) {
    if (fs::exists(folder / kFile)) throw std::runtime_error("já existe uma campanha em " + utf8(folder));
    fs::create_directories(folder);
    Campaign c;
    c.folder_ = folder;
    c.append(std::string(kMagic) + "\ncriada " + today() + (test ? " teste\n" : " real\n"));
    return open(folder);
}

Campaign Campaign::open(const fs::path& folder) {
    std::ifstream in(folder / kFile, std::ios::binary);
    if (!in) throw std::runtime_error("não há uma campanha em " + utf8(folder));
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    // A power failure can cut the last line, or leave zeros in its place: that line was not written.
    const size_t whole = text.rfind('\n') == std::string::npos ? 0 : text.rfind('\n') + 1;
    if (whole != text.size()) {
        text.resize(whole);
        fs::resize_file(folder / kFile, whole);
    }
    Campaign c;
    c.folder_ = folder;
    std::istringstream lines(text);
    std::string l;
    for (unsigned number = 1; std::getline(lines, l); ++number) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        try {
            if (number == 1) { if (l != kMagic) throw std::runtime_error("não é uma campanha desta versão"); }
            else if (number == 2) {
                Words w{l};
                if (w.word() != "criada") throw std::runtime_error("falta a data");
                c.created_ = w.word();
                const auto kind = w.word();
                if (kind != "real" && kind != "teste") throw std::runtime_error("tipo desconhecido: " + kind);
                c.test_ = kind == "teste";
                w.done();
            } else c.line(l);
        } catch (const std::exception& error) {
            throw std::runtime_error(std::string(kFile) + ", linha " + std::to_string(number) + ": " + error.what());
        }
    }
    if (c.created_.empty()) throw std::runtime_error(std::string(kFile) + ": o começo está incompleto");
    return c;
}

CampaignSession& Campaign::at(unsigned n) {
    if (!n || n > sessions_.size()) throw std::runtime_error("sessão desconhecida: " + std::to_string(n));
    return sessions_[n - 1];
}

void Campaign::line(const std::string& text) {
    using State = CampaignSession::State;
    Words w{text};
    const auto kind = w.word();
    const unsigned n = w.count();
    if (kind == "aberta") {
        if (n != sessions_.size() + 1) throw std::runtime_error("sessão fora de ordem");
        if (pending()) throw std::runtime_error("a sessão anterior não terminou");
        CampaignSession s;
        s.number = n;
        s.opened = w.word();
        s.version = w.word();
        s.program = w.sha();
        w.done();
        sessions_.push_back(std::move(s));
        return;
    }
    auto& s = at(n);
    if (kind == "conferida") {
        if (s.state != State::Closed) throw std::runtime_error("a sessão conferida não está na campanha");
        s.checked = w.word();
        s.checkedBy = w.sha();
        w.done();
        return;
    }
    if (s.state != State::Open || n != sessions_.size()) throw std::runtime_error("a sessão já tinha terminado");
    if (kind == "selo") {
        auto sha = w.sha();
        const std::string path(w.rest);
        if (path.empty()) throw std::runtime_error("falta o arquivo");
        // A power failure while sealing leaves some seals; the session is sealed again from the first file.
        for (const auto& seal : s.seals) if (seal.first == path) { s.seals.clear(); break; }
        s.seals.emplace_back(path, std::move(sha));
    } else if (kind == "fechada") {
        s.ended = w.word();
        if (w.count() != s.seals.size() || s.seals.empty()) throw std::runtime_error("faltam selos");
        w.done();
        s.state = State::Closed;
    } else if (kind == "vazia") {
        s.ended = w.word();
        w.done();
        s.state = State::Empty;
    } else if (kind == "perdida") {
        s.ended = w.word();
        s.reason = w.rest;
        s.state = State::Lost;
    } else throw std::runtime_error("linha desconhecida: " + kind);
}

void Campaign::append(const std::string& lines) {
    std::ofstream out(folder_ / kFile, std::ios::binary | std::ios::app);
    out << lines;
    out.flush();
    if (!out) throw std::runtime_error("não foi possível escrever em " + utf8(folder_) + " (o disco está cheio?)");
}

fs::path Campaign::sessionFolder(unsigned n) const { return folder_ / ("sessao_" + number3(n)); }

const CampaignSession* Campaign::pending() const {
    return !sessions_.empty() && sessions_.back().state == CampaignSession::State::Open ? &sessions_.back() : nullptr;
}

const CampaignSession* Campaign::before(unsigned n) const {
    for (size_t i = std::min<size_t>(n ? n - 1 : 0, sessions_.size()); i--;)
        if (sessions_[i].state == CampaignSession::State::Closed) return &sessions_[i];
    return nullptr;
}

// ---- Playing ----

Campaign::Next Campaign::begin(const std::string& version, const std::string& program) {
    if (pending()) throw std::runtime_error("a sessão anterior ainda está aberta");
    std::error_code ec;
    if (const auto space = fs::space(folder_, ec); !ec && space.available < kFreeSpace)
        throw std::runtime_error("há menos de 200 MB livres no disco da campanha");
    const unsigned n = unsigned(sessions_.size()) + 1;
    Next next;
    next.folder = sessionFolder(n);
    if (fs::exists(next.folder)) throw std::runtime_error("a pasta da sessão já existe: " + utf8(next.folder));
    std::optional<Proven> flash, card;
    if (const auto* last = before(n)) {
        const auto folder = sessionFolder(last->number);
        const auto session = port::readSession(folder / kRecording);
        flash = proven(provenFlashes(session), imagesOf(flashStoreIn(folder / "fim"), flashStoreIn(folder / "inicio")));
        card = proven(provenCards(session), imagesOf(cardStoreIn(folder / "fim"), cardStoreIn(folder / "inicio")));
        if (!flash || !card) throw std::runtime_error("os saves da " + named(last->number) + " não são os que ela gravou");
        if (!card->newest) next.notice = "O último save da " + named(last->number) + " não chegou ao disco. O jogo começa do save anterior.";
    }
    const std::string text = "aberta " + std::to_string(n) + ' ' + today() + ' ' + oneWord(version) + ' ' + program;
    append(text + '\n');
    line(text);
    fs::create_directories(next.folder / "inicio");
    if (flash && (flashStoreIn(next.folder / "inicio").save(flash->data) || cardStoreIn(next.folder / "inicio").save(card->data)))
        throw std::runtime_error("não foi possível escrever em " + utf8(next.folder));
    return next;
}

void Campaign::finish() {
    const auto* s = pending();
    if (!s) return;
    const unsigned n = s->number;
    const auto folder = sessionFolder(n);
    std::string lines;
    if (!fs::exists(folder / kRecording)) lines = "vazia " + std::to_string(n) + ' ' + today();
    else {
        try {
            const auto session = port::readSession(folder / kRecording);
            if (session.digests.empty() && !session.end) lines = "vazia " + std::to_string(n) + ' ' + today();
        } catch (const std::exception& error) {
            lines = "perdida " + std::to_string(n) + ' ' + today() + ' ' + oneLine(error.what());
        }
    }
    if (lines.empty()) {
        std::vector<std::string> files;
        for (const auto& f : fs::recursive_directory_iterator(folder))
            if (f.is_regular_file()) files.push_back(utf8(fs::relative(f.path(), folder)));
        std::sort(files.begin(), files.end());
        for (const auto& f : files) {
            const std::u8string path(f.begin(), f.end());
            lines += "selo " + std::to_string(n) + ' ' + fileSha256(folder / fs::path(path)) + ' ' + f + '\n';
        }
        lines += "fechada " + std::to_string(n) + ' ' + today() + ' ' + std::to_string(files.size());
    }
    std::istringstream in(lines);
    append(lines + '\n');
    for (std::string l; std::getline(in, l);) line(l);
}

SessionFacts Campaign::facts(const CampaignSession& s) const {
    SessionFacts f;
    try {
        const auto session = port::readSession(sessionFolder(s.number) / kRecording);
        f.readable = true;
        f.fields = session.digests.size();
        f.saves = session.saves.size();
        f.marks = session.marks.size();
        if (!session.saves.empty()) f.lastSave = session.saves.back().field;
        if (!session.end) f.end = "interrompida";
        else if (session.end->reason == port::SessionEnd::Closed) f.end = "janela fechada";
        else if (session.end->reason == port::SessionEnd::GameExit) f.end = "saída pelo jogo";
        else f.end = "erro: " + session.end->text;
    } catch (const std::exception& error) { f.error = error.what(); }
    return f;
}

std::vector<std::string> Campaign::altered(const CampaignSession& s) const {
    std::vector<std::string> out;
    const auto folder = sessionFolder(s.number);
    if (!fs::is_directory(folder)) return {"a pasta da " + named(s.number) + " não existe mais"};
    std::set<std::string> sealed;
    for (const auto& [path, sha] : s.seals) {
        sealed.insert(path);
        const std::u8string name(path.begin(), path.end());
        const auto file = folder / fs::path(name);
        if (!fs::exists(file)) out.push_back(named(s.number) + ": falta o arquivo " + path);
        else {
            std::string now;
            try { now = fileSha256(file); } catch (const std::exception&) {}
            if (now != sha) out.push_back(named(s.number) + ": o arquivo " + path + " foi alterado");
        }
    }
    for (const auto& f : fs::recursive_directory_iterator(folder))
        if (f.is_regular_file())
            if (const auto path = utf8(fs::relative(f.path(), folder)); !sealed.count(path))
                out.push_back(named(s.number) + ": o arquivo " + path + " não estava lá quando ela terminou");
    return out;
}

// ---- The check ----

fs::path Campaign::coverageFile(const CampaignSession& s) const { return folder_ / "cobertura" / ("sessao_" + number3(s.number) + ".txt"); }

namespace {
CoverageKey coverageKey(const CampaignSession& s, const std::string& program) {
    for (const auto& [path, sha] : s.seals) if (path == Campaign::kRecording) return {sha, program};
    return {"?", program};
}
} // namespace

Campaign::Verdict Campaign::verify(const Replay& replay, const Check& check) {
    using State = CampaignSession::State;
    Verdict v;
    struct Job {
        const CampaignSession* s;
        port::Session session;
        std::vector<uint8_t> flash, card;
        bool skip = false, same = false;
        std::string text;
        std::optional<boot::Coverage> seen;
    };
    std::vector<Job> jobs;
    std::set<std::string> programs, versions;
    const port::Session* last = nullptr;
    const CampaignSession* lastEntry = nullptr;
    jobs.reserve(sessions_.size()); // `last` points into it
    for (const auto& s : sessions_) {
        if (s.state == State::Open) { v.problems.push_back(named(s.number) + ": ainda não terminou"); continue; }
        if (s.state == State::Empty) { v.notes.push_back(named(s.number) + ": nada foi gravado; fica fora da campanha"); continue; }
        if (s.state == State::Lost) {
            v.notes.push_back(named(s.number) + ": a gravação não pôde ser lida e fica fora da campanha (" + s.reason + ")");
            continue;
        }
        programs.insert(s.program);
        versions.insert(s.version);
        for (auto& text : altered(s)) v.problems.push_back(std::move(text));
        const auto folder = sessionFolder(s.number);
        Job job{&s, {}, {}, {}, false, false, {}, {}};
        try {
            job.session = port::readSession(folder / kRecording);
            job.flash = flashStoreIn(folder / "inicio").load().data;
            job.card = cardStoreIn(folder / "inicio").load().data;
            if (job.flash.empty() || job.card.empty()) throw std::runtime_error("faltam os saves do começo");
        } catch (const std::exception& error) {
            v.problems.push_back(named(s.number) + ": não pode ser lida (" + error.what() + ")");
            v.sessions.push_back({s.number, false, "não pode ser lida"});
            last = nullptr;
            lastEntry = &s;
            continue;
        }
        const auto& h = job.session.header;
        // Where it starts. The console writes its clock into the flash at power-on.
        auto starts = [&](std::vector<uint8_t> flash) {
            legacy::stampSettings(flash, h.clock);
            return native::crc32(flash) == h.flash;
        };
        if (!lastEntry) {
            if (!starts(legacy::makeDefaultFlash(h.clock, kConsoleId)) || native::crc32(boot::VmuDevice::blank()) != h.card)
                v.problems.push_back(named(s.number) + ": é a primeira e não começa de um console novo com o cartão vazio");
        } else if (last) {
            const auto before = sessionFolder(lastEntry->number);
            const auto cards = provenCards(*last), flashes = provenFlashes(*last);
            bool flashOk = false;
            for (auto& image : imagesOf(flashStoreIn(before / "fim"), flashStoreIn(before / "inicio")))
                if (has(flashes, native::crc32(image)) && starts(image)) flashOk = true;
            if (!flashOk || !has(cards, h.card))
                v.problems.push_back(named(s.number) + ": não começa dos saves que a " + named(lastEntry->number) + " deixou");
            else if (h.card != cards.front())
                v.notes.push_back(named(s.number) + ": começa do save anterior ao último da " + named(lastEntry->number));
        }
        if (!job.session.end) v.notes.push_back(named(s.number) + ": foi interrompida; vale até o último instante gravado");
        else if (job.session.end->reason == port::SessionEnd::Error)
            v.notes.push_back(named(s.number) + ": terminou com um erro do jogo (" + job.session.end->text + ")");
        if (check.onlyNew && s.checkedBy == check.program) {
            job.seen = readCoverage(coverageFile(s), coverageKey(s, check.program));
            job.skip = job.seen.has_value(); // without it the session has to be played again
        }
        v.fields += job.session.digests.size();
        jobs.push_back(std::move(job));
        last = &jobs.back().session;
        lastEntry = &s;
    }
    if (jobs.empty() && v.problems.empty()) v.problems.push_back("a campanha ainda não tem nenhuma sessão gravada");
    if (versions.size() > 1 || programs.size() > 1) {
        std::string text = "o jogo foi atualizado durante a campanha; versões:";
        for (const auto& name : versions) text += ' ' + name;
        v.notes.push_back(text);
    }
    if (!programs.empty() && !programs.count(check.program)) v.notes.push_back("a conferência usou um programa diferente do que gravou as sessões");

    // Every session is played again, the longest first, a few at a time.
    std::vector<Job*> order;
    uint64_t total = 0;
    for (auto& j : jobs) if (!j.skip) { order.push_back(&j); total += j.session.digests.size(); }
    std::stable_sort(order.begin(), order.end(), [](const Job* a, const Job* b) { return a->session.digests.size() > b->session.digests.size(); });
    std::atomic<uint64_t> done{0};
    std::atomic<size_t> next{0};
    struct Cancelled {};
    auto work = [&] {
        for (size_t i; (i = next++) < order.size();) {
            auto& j = *order[i];
            uint64_t before = 0;
            auto advance = [&](uint64_t field) {
                const uint64_t now = done += field - before;
                before = field;
                if (check.progress) check.progress(now, total);
            };
            try {
                auto r = replay(j.session, j.flash, j.card, [&](uint64_t field) {
                    if (check.cancel && *check.cancel) throw Cancelled{};
                    advance(field);
                });
                j.same = r.same;
                if (r.same) j.seen = std::move(r.coverage);
                if (!r.same)
                    j.text = "a reprodução ficou diferente no campo " + std::to_string(r.field) + ", aos " + playedTime(r.field) + " (" + inPortuguese(r.what) + ")";
            } catch (const Cancelled&) { return; }
            catch (const std::exception& error) { j.text = "não foi reproduzida (" + inPortuguese(error.what()) + ")"; }
            advance(j.session.digests.size());
        }
    };
    std::vector<std::future<void>> workers;
    for (size_t i = 0; i < std::min<size_t>(std::max(1u, check.workers), order.size()); ++i) workers.push_back(std::async(std::launch::async, work));
    for (auto& w : workers) w.get();
    v.cancelled = check.cancel && *check.cancel;

    std::string checked;
    for (const auto& j : jobs) {
        const auto n = j.s->number;
        if (j.skip) v.sessions.push_back({n, true, "igual (conferida em " + shown(j.s->checked) + ")"});
        else if (j.same) {
            v.sessions.push_back({n, true, "igual"});
            checked += "conferida " + std::to_string(n) + ' ' + today() + ' ' + check.program + '\n';
        } else if (!j.text.empty()) {
            v.sessions.push_back({n, false, j.text});
            v.problems.push_back(named(n) + ": " + j.text);
        }
        if (!j.seen) continue;
        const auto& end = j.seen->end;
        if (end.both()) {
            v.complete = true;
            v.notes.push_back(named(n) + ": chegou ao fim do jogo aos " + playedTime(std::max(end.disc, end.memory)) + ", " + endingName(end));
        } else if (end.disc || end.memory)
            v.notes.push_back(named(n) + ": só um dos dois sinais do fim do jogo apareceu (" + (end.disc ? "a música dos créditos" : "a cena dos créditos") +
                              "); o fim não é contado");
        if (v.seen) v.seen->add(*j.seen);
        else v.seen = *j.seen;
    }
    std::sort(v.sessions.begin(), v.sessions.end(), [](const auto& a, const auto& b) { return a.number < b.number; });
    // A good replay is only worth keeping for files that are the sealed ones.
    if (!checked.empty() && v.problems.empty()) {
        for (const auto& j : jobs) if (!j.skip && j.same && j.seen) writeCoverage(coverageFile(*j.s), coverageKey(*j.s, check.program), *j.seen);
        append(checked);
        std::istringstream in(checked);
        for (std::string l; std::getline(in, l);) line(l);
    }
    return v;
}

std::string Campaign::Verdict::headline(bool test) const {
    if (cancelled) return "CONFERÊNCIA CANCELADA";
    if (!ok()) return "REPROVADA";
    if (test) return "TESTE REPRODUZIDO: todas as sessões são iguais (um teste nunca é aprovado)";
    if (!complete) return "REPRODUZIDA, MAS INCOMPLETA: todas as sessões são iguais; os créditos do fim do jogo ainda não apareceram";
    return "APROVADA";
}

std::string Campaign::report(const Verdict& v) const {
    std::ostringstream out;
    out << "Campanha do Illbleed Recompiled" << (test_ ? " (teste)" : "") << "\n"
        << "Criada em " << shown(created_) << ", conferida em " << shown(today()) << "\n\n"
        << "Resultado: " << v.headline(test_) << "\n"
        << "Tempo gravado: " << playedTime(v.fields) << " em " << v.sessions.size() << (v.sessions.size() == 1 ? " sessão" : " sessões") << "\n";
    auto list = [&](const char* title, const std::vector<std::string>& texts) {
        if (texts.empty()) return;
        out << "\n" << title << "\n";
        for (const auto& t : texts) out << "- " << t << "\n";
    };
    list("Problemas:", v.problems);
    out << "\nSessões:\n";
    for (const auto& l : v.sessions) {
        const auto& s = sessions_[l.number - 1];
        const auto f = facts(s);
        out << "- " << number3(l.number) << "  " << shown(s.opened) << "  versão " << s.version << "  " << playedTime(f.fields) << "  "
            << f.saves << (f.saves == 1 ? " save" : " saves") << "  " << f.end << "  " << l.text << "\n";
    }
    list("Observações:", v.notes);
    if (v.seen) list("O que a campanha viu do jogo (a lista completa está em cobertura.txt):", coverageSummary(*v.seen));
    return out.str();
}

void Campaign::writeReport(const Verdict& v) const {
    const auto write = [&](const char* name, const std::string& text) {
        std::ofstream out(folder_ / name, std::ios::binary | std::ios::trunc);
        out << "\xEF\xBB\xBF" << text; // the mark, so every editor shows the accents
        out.flush();
        if (!out) throw std::runtime_error("não foi possível escrever o relatório em " + utf8(folder_));
    };
    write(kReport, report(v));
    if (v.seen) write(kCoverage, coverageList(*v.seen));
}

} // namespace ib::app
