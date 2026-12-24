// SPDX-License-Identifier: MIT
#include "coverage_report.hpp"

#include "ib/save_store.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <span>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;
namespace ib::app {
namespace {
constexpr const char* kMagic = "ILLBLEED-COBERTURA 1";

std::string head(const CoverageKey& key) {
    return std::string(kMagic) + "\ngravacao " + key.recording + "\nprograma " + key.program + '\n';
}
std::string sum(const std::string& text) {
    char out[24];
    std::snprintf(out, sizeof out, "soma %08x\n", native::crc32(std::span(reinterpret_cast<const uint8_t*>(text.data()), text.size())));
    return out;
}
// Names of the native services (system/bus/services.hpp), by number.
const char* const kServices[] = {"?", "temporizadores", "relógio", "controle do som", "informações do sistema", "cabo de vídeo", "porta serial",
                                 "interrupções", "fila do barramento", "envio das listas de desenho", "tempos do leitor de disco", "barramento G2",
                                 "controles e cartões", "interface de vídeo", "estado do vídeo", "memória de texturas", "níveis de interrupção",
                                 "barramento do sistema", "tabelas de partida", "memória do som", "cache"};
std::string kind(const std::string& path) {
    const size_t dot = path.rfind('.');
    return dot == std::string::npos || path.find('/', dot) != std::string::npos ? "sem extensão" : path.substr(dot + 1);
}
// Only what the format itself says.
std::string kindName(const std::string& k) {
    static const std::map<std::string, std::string> names = {{"SFD", "filmes"}, {"ADX", "músicas"}, {"AFS", "pacotes de som"}, {"EVE", "eventos"},
                                                              {"SPC", "pacotes de cena"}, {"NT", "texturas"}, {"PVR", "texturas"}, {"NJ", "modelos"}};
    const auto i = names.find(k);
    return i == names.end() ? k : k + " (" + i->second + ")";
}
struct Count { size_t seen = 0, whole = 0, all = 0; };
bool whole(const boot::Coverage::File& f) { return f.seen() == f.sectors; }
std::map<std::string, Count> kinds(const boot::Coverage& c) {
    std::map<std::string, Count> out;
    for (const auto& [path, f] : c.files) {
        auto& k = out[kind(path)];
        ++k.all;
        k.seen += !f.read.empty();
        k.whole += !f.read.empty() && whole(f);
    }
    return out;
}
template <class Map, class Test> size_t count(const Map& m, Test&& test) {
    return size_t(std::count_if(m.begin(), m.end(), [&](const auto& e) { return test(e.second); }));
}
std::string part(size_t some, size_t all) { return std::to_string(some) + " de " + std::to_string(all); }
// Several to a line.
void columns(std::ostringstream& out, const std::vector<std::string>& words) {
    size_t used = 0;
    for (const auto& w : words) {
        if (used && used + w.size() + 2 > 110) { out << '\n'; used = 0; }
        out << "  " << w;
        used += w.size() + 2;
    }
    if (used) out << '\n';
}
} // namespace

void writeCoverage(const fs::path& file, const CoverageKey& key, const boot::Coverage& c) {
    std::string text = head(key) + c.text();
    text += sum(text);
    fs::create_directories(file.parent_path());
    fs::path part = file;
    part += ".novo";
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        out << text;
        out.flush();
        if (!out) throw std::runtime_error("não foi possível escrever a cobertura (o disco está cheio?)");
    }
    fs::rename(part, file);
}

std::optional<boot::Coverage> readCoverage(const fs::path& file, const CoverageKey& key) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::string start = head(key);
    constexpr size_t kSum = 14; // "soma ", 8 digits and the end of the line
    if (text.size() < start.size() + kSum || text.compare(0, start.size(), start) != 0) return std::nullopt;
    const std::string body = text.substr(0, text.size() - kSum);
    if (text.compare(body.size(), kSum, sum(body)) != 0) return std::nullopt;
    try { return boot::Coverage::parse(std::string_view(body).substr(start.size())); }
    catch (const std::exception&) { return std::nullopt; }
}

std::string endingName(const boot::Coverage::End& end) { return end.which ? std::string("final ") + end.which : "final não identificado"; }

std::vector<std::string> coverageSummary(const boot::Coverage& c) {
    std::vector<std::string> out;
    out.push_back(c.end.both() ? "fim do jogo: visto, " + endingName(c.end) : "fim do jogo: não visto");
    const auto read = [](const auto& f) { return !f.read.empty(); };
    out.push_back("arquivos do disco lidos: " + part(count(c.files, read), c.files.size()));
    const auto by = kinds(c);
    for (const char* k : {"SFD", "EVE", "ADX"})
        if (const auto i = by.find(k); i != by.end()) out.push_back(kindName(k) + ": " + part(i->second.seen, i->second.all));
    out.push_back("cenas do jogo: " + part(count(c.scenes, [](const auto& s) { return s.fields != 0; }), c.scenes.size()));
    out.push_back("rotinas do jogo: " + part(count(c.routines, [](bool ran) { return ran; }), c.routines.size()));
    out.push_back("serviços nativos usados pelo código do jogo: " + part(count(c.services, [](uint64_t n) { return n != 0; }), c.services.size()));
    return out;
}

std::string coverageList(const boot::Coverage& c) {
    std::ostringstream out;
    out << "O que a campanha viu do jogo\n\n";
    for (const auto& l : coverageSummary(c)) out << "- " << l << '\n';
    out << "\nO que não foi visto não é um defeito: há finais, caminhos e textos que uma partida só não mostra.\n";

    out << "\nArquivos do disco, por tipo (lidos, inteiros, no disco)\n";
    const auto by = kinds(c);
    for (const auto& [k, n] : by) out << "  " << kindName(k) << ": " << n.seen << ", " << n.whole << ", " << n.all << '\n';

    out << "\nCenas do jogo (campos)\n";
    std::vector<std::string> words;
    for (const auto& [id, s] : c.scenes) if (s.fields) out << "  " << id << ' ' << s.name << ": " << s.fields << '\n';
    out << "\nCenas nunca vistas\n";
    for (const auto& [id, s] : c.scenes) if (!s.fields) words.push_back(std::to_string(id) + ' ' + s.name);
    columns(out, words);

    out << "\nServiços nativos que o código do jogo nunca usou\n"
           "(as funções de hardware já reescritas não passam por esta conta)\n";
    words.clear();
    for (const auto& [id, n] : c.services) if (!n) words.push_back(std::string(id < std::size(kServices) ? kServices[id] : "?") + ';');
    columns(out, words);

    out << "\nArquivos lidos em parte (setores)\n";
    words.clear();
    for (const auto& [path, f] : c.files) if (!f.read.empty() && !whole(f)) words.push_back(path + ' ' + std::to_string(f.seen()) + '/' + std::to_string(f.sectors));
    columns(out, words);

    out << "\nArquivos nunca lidos\n";
    for (const auto& [k, n] : by) {
        if (n.seen == n.all) continue;
        out << ' ' << kindName(k) << ": " << n.all - n.seen << '\n';
        words.clear();
        for (const auto& [path, f] : c.files) if (f.read.empty() && kind(path) == k) words.push_back(path);
        columns(out, words);
    }

    out << "\nRotinas do jogo que nunca rodaram (endereços)\n"
           "(a lista vem do próprio código e é quase completa: chamadas por tabelas de fora do programa podem faltar)\n";
    words.clear();
    for (const auto& [at, ran] : c.routines) {
        if (ran) continue;
        char text[16];
        std::snprintf(text, sizeof text, "%08x", at);
        words.push_back(text);
    }
    columns(out, words);
    return out.str();
}

} // namespace ib::app
