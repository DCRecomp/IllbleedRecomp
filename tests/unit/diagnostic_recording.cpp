// SPDX-License-Identifier: MIT
// Diagnostic recording (F5): what is kept before the key, the limits, the
// numbers of the report (computed by hand), the files and what must not appear.
#include "ib/diagnostic_recording.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

using namespace ib::native;
namespace fs = std::filesystem;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; }
}
bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }
std::string readAll(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
FieldSample at(int64_t startUs, int64_t emulationUs = 5000) {
    FieldSample s;
    s.startUs = startUs;
    s.field = uint64_t(startUs / 16683);
    s.emulationUs = emulationUs;
    s.audioQueueMs = 50;
    return s;
}

void testHistory() {
    DiagnosticRecording r;
    // One field per 0.1 s for 25 s: only the last 10 s before the key stay (101 fields, 15.0 to 25.0 s).
    for (int i = 0; i <= 250; ++i) r.add(at(int64_t(i) * 100'000));
    check(!r.active() && r.captured().empty(), "nothing recorded before the key");
    r.start(25'050'000);
    check(r.active() && r.captured().size() == 101 && r.captured().front().startUs == 15'000'000, "ten seconds before the key");
    r.add(at(25'100'000));
    check(r.captured().size() == 102, "fields after the key are recorded");
    r.cancel();
    check(!r.active() && r.captured().empty(), "a cancelled recording is empty");
    r.add(at(25'200'000));
    r.start(25'300'000);
    check(r.captured().size() == 1, "a cancelled recording leaves nothing behind");
}

void testLimit() {
    DiagnosticRecording r;
    r.start(0);
    for (size_t i = 0; i < DiagnosticRecording::kMaxFields + 5; ++i) r.add(at(int64_t(i) * 16683));
    check(r.full() && r.captured().size() == DiagnosticRecording::kMaxFields, "the recording stops growing at the limit");
    check(has(r.report({}), "atingiu o limite"), "the report says that the limit was reached");
}

void testReport() {
    DiagnosticRecording r;
    r.note(500'000, "erro\nem duas linhas");
    auto before = at(900'000, 4000);
    before.sleepUs = 12'000;
    r.add(before);
    r.start(1'000'000);
    auto a = at(1'100'000, 10'000); // 10 ms of work, 6 ms given back
    a.sleepUs = 6000;
    a.renders = 1;
    a.renderUs = 3000; // the picture: 3 ms beside the game, 2 of them by the card
    a.cardUs = 2000;
    a.copyUs = 400;
    auto b = at(1'200'000, 20'000); // 40 ms: 20 emulation, 2 sound, 8 renderer, 4 disc, 5 display, 1 other
    b.soundUs = 2000;
    b.renderWaitUs = 8000;
    b.discUs = 4000;
    b.presentUs = 5000;
    b.otherUs = 1000;
    b.underruns = 3;
    b.audioQueueMs = 0;
    b.lastSector = 45678;
    b.sectors = 2;
    b.renders = 1;
    b.renderUs = 5000;
    b.cardUs = 4000;
    b.copyUs = 600;
    auto c = at(2'100'000, 6000); // the wait ended 3 ms late
    c.sleepUs = 22'000;
    c.oversleepUs = 3000;
    c.droppedFrames = 735;
    c.pad.buttons = 8;
    c.pad.stickX = 0;
    c.afterPause = true;
    for (const auto& s : {a, b, c}) r.add(s);
    const std::string text = r.report({{"versao", "teste"}});
    check(has(text, "versao: teste\n"), "context lines");
    check(has(text, "campos gravados: 4 (1 de antes do F5)"), "fields before and after the key");
    // 4 fields in (4+12)+(10+6)+40+(6+22) = 100 ms; 2 pictures.
    check(has(text, "campos por segundo: 40.00 "), "fields per second");
    check(has(text, "quadros desenhados por segundo: 20.00"), "pictures per second");
    // Work 4, 6, 10, 40: mean 15, median (index 1) 6, 95% (index 2) 10, largest 40.
    check(has(text, "media 15.00, mediana 6.00, 95% 10.00, 99% 10.00, maior 40.00"), "work per field");
    check(has(text, "limite: 1 / 1 / 0\n"), "fields above the budget");
    check(has(text, "tempo nos campos lentos: emulacao 50%, som 5%, espera do desenho 20%, disco 10%, exibicao 12%, resto 2%") ||
              has(text, "tempo nos campos lentos: emulacao 50%, som 5%, espera do desenho 20%, disco 10%, exibicao 13%, resto 3%"),
          "where the slow fields spent their time");
    check(has(text, "desenho de um quadro, ao lado do jogo (ms): 4.00, dos quais placa de video 3.00, copia da imagem 0.50\n"), "the time of a picture");
    check(has(text, "mais de 2 ms: 1 (maior: 3.00 ms)"), "late waits");
    check(has(text, "som: 3 faltas, 735 amostras descartadas, menor fila 0 ms"), "sound");
    check(has(text, "resto\tsetor\n200\t71\t40.00\t20.00\t2.00\t8.00\t4.00\t5.00\t1.00\t45678\n"), "the slowest field comes first");
    check(has(text, "\n-1\t1\t4.00\t4.00\t0\t50\t0\t0\n0\t2\t25.00\t40.00\t1\t0\t3\t2\n1\t1\t6.00\t6.00\t0\t50\t0\t0\n"),
          "second by second");
    check(has(text, "-500\terro em duas linhas\n"), "recent errors, one per line");
    const std::string table = r.table();
    check(std::count(table.begin(), table.end(), '\n') == 5, "one row per field and the header");
    const std::string header = table.substr(0, table.find('\n')), last = table.substr(table.rfind('\n', table.size() - 2) + 1);
    check(std::count(header.begin(), header.end(), '\t') == std::count(last.begin(), last.end(), '\t'), "as many values as names");
    check(last == "1100.0\t125\t6000\t0\t0\t0\t0\t0\t22000\t3000\t0\t0\t0\t0\t50.0\t0\t735\t1\t8\t0\t0\t-128\t0\n", "values of a row");
    DiagnosticRecording empty;
    empty.start(0);
    check(has(empty.report({}), "nenhum campo gravado"), "a recording without fields still has a report");
}

void testEvents() {
    DiagnosticRecording r;
    for (int i = 0; i < 60; ++i) r.note(i, "evento " + std::to_string(i) + ".");
    r.start(0);
    r.add(at(1));
    const auto text = r.report({});
    check(!has(text, "evento 9.") && has(text, "evento 10.") && has(text, "evento 59."), "only the last 50 events");
}

void testFiles(const fs::path& root) {
    DiagnosticRecording r;
    r.add(at(0));
    r.start(1000);
    r.add(at(17'000));
    // 1280x4 reduces to 640x2; the top left pixel is R=1, G=2, B=3 and the file starts with the bottom row.
    std::vector<uint32_t> pixels(1280 * 4, 0xff000000u);
    pixels[0] = 0xff030201u;
    const fs::path out = r.save(root, "bug-1", {{"versao", "teste"}}, {pixels, 1280, 4});
    check(out == root / "bug-1" && !r.active(), "saved folder");
    check(!fs::exists(root / "bug-1.tmp"), "no temporary folder is left");
    size_t files = 0;
    for (const auto& entry : fs::directory_iterator(out)) { (void)entry; ++files; }
    check(files == 3, "exactly three files");
    check(has(readAll(out / "relatorio.txt"), "campos gravados: 2"), "relatorio.txt");
    check(has(readAll(out / "quadros.tsv"), "ms\tcampo\t"), "quadros.tsv");
    const std::string bmp = readAll(out / "captura.bmp");
    check(bmp.size() == 54 + 2 * 1920 && bmp.substr(0, 2) == "BM" && bmp[54] == 0 && bmp[54 + 1920] == 3 &&
              bmp[55 + 1920] == 2 && bmp[56 + 1920] == 1, "captura.bmp");
    // The same name again: nothing is overwritten.
    r.start(2000);
    r.add(at(34'000));
    bool refused = false;
    try { r.save(root, "bug-1", {}, {}); } catch (const std::exception&) { refused = true; }
    check(refused && has(readAll(out / "relatorio.txt"), "campos gravados: 2"), "an existing report is kept");
    check(!r.active() && !fs::exists(root / "bug-1.tmp"), "a refused save ends the recording and leaves nothing behind");
    // No picture yet: the other two files are saved.
    r.start(3000);
    r.add(at(51'000));
    check(!fs::exists(r.save(root, "bug-2", {}, {}) / "captura.bmp"), "no screenshot without a picture");
}

void testPrivacy() {
    const ReportLines names{{"D:\\Jogos\\Illbleed", "<jogo>"}, {"C:\\Users\\Maria Silva", "<pasta do usuario>"}, {"Maria Silva", "<usuario>"}};
    check(hidePrivate("cannot open d:/jogos/illbleed/data/x", names) == "cannot open <jogo>/data/x", "game folder, any case and slash");
    check(hidePrivate("C:\\Users\\Maria Silva\\a; C:\\Users\\Maria Silva\\b", names) == "<pasta do usuario>\\a; <pasta do usuario>\\b",
          "every occurrence");
    check(hidePrivate("dono: maria silva", names) == "dono: <usuario>", "user name outside a path");
    check(hidePrivate("E:\\users\\Outra Pessoa\\z e F:/Users/ana/w", {}) == "E:\\users\\<usuario>\\z e F:/Users/<usuario>/w",
          "user folders that are not in the list");
    check(hidePrivate("nada aqui", names) == "nada aqui", "other text is unchanged");
}

struct FakeDisc final : ib::port::DiscSource {
    std::vector<ib::port::DiscTrack> tracks() const override { return {{3, 45000, 100, true}}; }
    std::string describe() const override { return "fake"; }
    ib::port::SectorRead read(uint32_t fad, uint32_t count, std::span<uint8_t> out) override {
        if (fad >= 45100) return {ib::port::ReadStatus::OutOfRange, 0};
        out[0] = 7;
        return {ib::port::ReadStatus::Ok, count};
    }
};
void testDisc() {
    FakeDisc below;
    MeteredDisc disc(below);
    std::vector<uint8_t> data(4096);
    const auto ok = disc.read(45010, 2, data);
    check(ok.status == ib::port::ReadStatus::Ok && ok.sectors == 2 && data[0] == 7, "the read reaches the disc below");
    check(disc.sectors == 2 && disc.lastSector == 45011 && disc.failures == 0, "sectors and place");
    check(disc.read(45100, 1, data).status == ib::port::ReadStatus::OutOfRange && disc.failures == 1 && disc.sectors == 2, "failed read");
    check(disc.tracks().size() == 1 && disc.describe() == "fake", "tracks and name");
}
} // namespace

int main() {
    const fs::path root = "diagnostic-recording-test";
    fs::remove_all(root);
    testHistory();
    testLimit();
    testReport();
    testEvents();
    testFiles(root);
    testPrivacy();
    testDisc();
    fs::remove_all(root);
    if (!failures) std::cout << "diagnostic recording ok\n";
    return failures ? 1 : 0;
}
