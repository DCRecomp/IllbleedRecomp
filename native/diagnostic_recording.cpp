// SPDX-License-Identifier: MIT
#include "ib/diagnostic_recording.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <stdexcept>

namespace ib::native {
namespace {

std::string ms(int64_t us) {
    char text[32];
    std::snprintf(text, sizeof text, "%.2f", double(us) / 1000.0);
    return text;
}
std::string percent(int64_t part, int64_t whole) {
    char text[32];
    std::snprintf(text, sizeof text, "%.0f%%", whole > 0 ? 100.0 * double(part) / double(whole) : 0.0);
    return text;
}

struct Parts {
    int64_t emulation = 0, sound = 0, renderWait = 0, disc = 0, present = 0, other = 0;
    void add(const FieldSample& s) {
        emulation += s.emulationUs;
        sound += s.soundUs;
        renderWait += s.renderWaitUs;
        disc += s.discUs;
        present += s.presentUs;
        other += s.otherUs;
    }
    std::string text() const {
        const int64_t all = emulation + sound + renderWait + disc + present + other;
        return "emulacao " + percent(emulation, all) + ", som " + percent(sound, all) + ", espera do desenho " + percent(renderWait, all) + ", disco " +
               percent(disc, all) + ", exibicao " + percent(present, all) + ", resto " + percent(other, all);
    }
};

char lower(char c) { return c == '/' ? '\\' : c >= 'A' && c <= 'Z' ? char(c + 32) : c; }

} // namespace

void DiagnosticRecording::add(const FieldSample& sample) {
    if (active_) {
        if (!full()) captured_.push_back(sample);
        return;
    }
    history_.push_back(sample);
    while (sample.startUs - history_.front().startUs > kHistoryUs) history_.pop_front();
}

void DiagnosticRecording::note(int64_t atUs, std::string text) {
    std::replace(text.begin(), text.end(), '\r', ' ');
    std::replace(text.begin(), text.end(), '\n', ' ');
    events_.emplace_back(atUs, std::move(text));
    if (events_.size() > kMaxEvents) events_.pop_front();
}

void DiagnosticRecording::start(int64_t nowUs) {
    captured_.assign(history_.begin(), history_.end());
    history_.clear();
    startedUs_ = nowUs;
    active_ = true;
}

void DiagnosticRecording::cancel() {
    active_ = false;
    captured_.clear();
}

std::string DiagnosticRecording::report(const ReportLines& context) const {
    std::string out;
    for (const auto& [name, value] : context) out += name + ": " + value + '\n';

    out += "\n== Resumo da gravacao ==\n";
    const size_t before = size_t(std::count_if(captured_.begin(), captured_.end(),
                                               [&](const FieldSample& s) { return s.startUs < startedUs_; }));
    out += "campos gravados: " + std::to_string(captured_.size()) + " (" + std::to_string(before) + " de antes do F5)\n";
    if (full()) out += "a gravacao atingiu o limite de tempo\n";
    if (captured_.empty()) return out + "nenhum campo gravado\n";

    std::vector<int64_t> work;
    Parts all, slow;
    int64_t total = 0, elapsed = 0, late = 0, worstOversleep = 0, drawing = 0, card = 0, copy = 0;
    uint64_t over1 = 0, over2 = 0, over3 = 0, underruns = 0, dropped = 0, renders = 0;
    float lowestQueue = captured_.front().audioQueueMs;
    for (const auto& s : captured_) {
        const int64_t w = s.workUs();
        work.push_back(w);
        total += w;
        elapsed += w + s.sleepUs;
        all.add(s);
        if (w > kFieldUs) { slow.add(s); ++over1; }
        over2 += w > 2 * kFieldUs;
        over3 += w > 3 * kFieldUs;
        if (s.oversleepUs > 2000) ++late;
        worstOversleep = std::max(worstOversleep, s.oversleepUs);
        underruns += s.underruns;
        dropped += s.droppedFrames;
        renders += s.renders;
        drawing += s.renderUs;
        card += s.cardUs;
        copy += s.copyUs;
        lowestQueue = std::min(lowestQueue, s.audioQueueMs);
    }
    std::sort(work.begin(), work.end());
    auto rank = [&](size_t p) { return work[(work.size() - 1) * p / 100]; };
    char line[200];
    std::snprintf(line, sizeof line, "campos por segundo: %.2f (certo: 59.94)\nquadros desenhados por segundo: %.2f\n",
                  elapsed > 0 ? double(captured_.size()) * 1e6 / double(elapsed) : 0.0,
                  elapsed > 0 ? double(renders) * 1e6 / double(elapsed) : 0.0);
    out += line;
    out += "trabalho por campo (ms; limite 16.68): media " + ms(total / int64_t(work.size())) + ", mediana " + ms(rank(50)) +
           ", 95% " + ms(rank(95)) + ", 99% " + ms(rank(99)) + ", maior " + ms(work.back()) + '\n';
    out += "campos acima de 1x / 2x / 3x do limite: " + std::to_string(over1) + " / " + std::to_string(over2) + " / " +
           std::to_string(over3) + '\n';
    out += "tempo em todos os campos: " + all.text() + '\n';
    if (const auto n = int64_t(renders))
        out += "desenho de um quadro, ao lado do jogo (ms): " + ms(drawing / n) + ", dos quais placa de video " + ms(card / n) +
               ", copia da imagem " + ms(copy / n) + '\n';
    if (over1) out += "tempo nos campos lentos: " + slow.text() + '\n';
    out += "esperas que passaram da hora em mais de 2 ms: " + std::to_string(late) + " (maior: " + ms(worstOversleep) + " ms)\n";
    std::snprintf(line, sizeof line, "som: %llu faltas, %llu amostras descartadas, menor fila %.0f ms\n",
                  static_cast<unsigned long long>(underruns), static_cast<unsigned long long>(dropped), double(lowestQueue));
    out += line;

    out += "\n== Campos mais lentos ==\nms\tcampo\ttrabalho_ms\temulacao\tsom\tespera_desenho\tdisco\texibicao\tresto\tsetor\n";
    std::vector<const FieldSample*> worst;
    for (const auto& s : captured_) worst.push_back(&s);
    const size_t shown = std::min<size_t>(20, worst.size());
    std::partial_sort(worst.begin(), worst.begin() + std::ptrdiff_t(shown), worst.end(), [](auto* a, auto* b) {
        return a->workUs() != b->workUs() ? a->workUs() > b->workUs() : a->startUs < b->startUs;
    });
    for (size_t i = 0; i < shown; ++i) {
        const auto& s = *worst[i];
        out += std::to_string((s.startUs - startedUs_) / 1000) + '\t' + std::to_string(s.field) + '\t' + ms(s.workUs()) + '\t' +
               ms(s.emulationUs) + '\t' + ms(s.soundUs) + '\t' + ms(s.renderWaitUs) + '\t' + ms(s.discUs) + '\t' + ms(s.presentUs) + '\t' +
               ms(s.otherUs) + '\t' + std::to_string(s.lastSector) + '\n';
    }

    out += "\n== Segundo a segundo (0 = F5) ==\nsegundo\tcampos\ttrabalho_medio_ms\tmaior_ms\tacima_do_limite\tfila_som_menor_ms\tfaltas_som\tsetores\n";
    for (size_t i = 0; i < captured_.size();) {
        // Whole seconds from the key; the seconds before it are negative.
        auto secondOf = [&](const FieldSample& s) {
            const int64_t d = s.startUs - startedUs_;
            return d >= 0 ? d / 1'000'000 : -((-d + 999'999) / 1'000'000);
        };
        const int64_t second = secondOf(captured_[i]);
        int64_t sum = 0, worstUs = 0;
        uint64_t n = 0, over = 0, gaps = 0, sectors = 0;
        float queue = captured_[i].audioQueueMs;
        for (; i < captured_.size() && secondOf(captured_[i]) == second; ++i, ++n) {
            const auto& s = captured_[i];
            sum += s.workUs();
            worstUs = std::max(worstUs, s.workUs());
            over += s.workUs() > kFieldUs;
            gaps += s.underruns;
            sectors += s.sectors;
            queue = std::min(queue, s.audioQueueMs);
        }
        out += std::to_string(second) + '\t' + std::to_string(n) + '\t' + ms(sum / int64_t(n)) + '\t' + ms(worstUs) + '\t' +
               std::to_string(over) + '\t' + std::to_string(int(queue)) + '\t' + std::to_string(gaps) + '\t' +
               std::to_string(sectors) + '\n';
    }

    out += "\n== Erros e avisos recentes (ms; 0 = F5) ==\n";
    if (events_.empty()) out += "nenhum\n";
    for (const auto& [at, text] : events_) out += std::to_string((at - startedUs_) / 1000) + '\t' + text + '\n';
    return out;
}

std::string DiagnosticRecording::table() const {
    std::string out = "ms\tcampo\temulacao_us\tsom_us\tespera_desenho_us\tdisco_us\texibicao_us\tresto_us\tsono_us\tatraso_us\tdesenho_paralelo_us\tdesenhos\t"
                      "setores\tultimo_setor\tfila_som_ms\tfaltas_som\tdescartes_som\tapos_pausa\tbotoes\tLT\tRT\tX\tY\n";
    char line[320];
    for (const auto& s : captured_) {
        const int n = std::snprintf(
            line, sizeof line,
            "%.1f\t%llu\t%lld\t%lld\t%lld\t%lld\t%lld\t%lld\t%lld\t%lld\t%lld\t%u\t%u\t%u\t%.1f\t%u\t%u\t%d\t%u\t%u\t%u\t%d\t%d\n",
            double(s.startUs - startedUs_) / 1000.0, static_cast<unsigned long long>(s.field),
            static_cast<long long>(s.emulationUs), static_cast<long long>(s.soundUs), static_cast<long long>(s.renderWaitUs), static_cast<long long>(s.discUs),
            static_cast<long long>(s.presentUs), static_cast<long long>(s.otherUs), static_cast<long long>(s.sleepUs),
            static_cast<long long>(s.oversleepUs), static_cast<long long>(s.renderUs), s.renders, s.sectors, s.lastSector, double(s.audioQueueMs), s.underruns,
            s.droppedFrames, int(s.afterPause), unsigned(s.pad.buttons), unsigned(s.pad.triggerL), unsigned(s.pad.triggerR),
            int(s.pad.stickX) - 128, int(s.pad.stickY) - 128);
        out.append(line, size_t(n));
    }
    return out;
}

std::filesystem::path DiagnosticRecording::save(const std::filesystem::path& root, const std::string& name,
                                                const ReportLines& context, const Picture& picture) {
    namespace fs = std::filesystem;
    active_ = false;
    const fs::path pending = root / (name + ".tmp"), ready = root / name;
    if (fs::exists(ready) || !fs::create_directories(pending)) throw std::runtime_error("a pasta do relatorio ja existe");
    auto write = [&](const char* file, const std::string& text) {
        std::ofstream out(pending / file, std::ios::binary | std::ios::trunc);
        out << text;
        out.close();
        if (!out) throw std::runtime_error(std::string("falha ao gravar ") + file);
    };
    write("relatorio.txt", report(context));
    write("quadros.tsv", table());
    if (!picture.rgba.empty() && !writeBmp(pending / "captura.bmp", picture))
        throw std::runtime_error("falha ao gravar captura.bmp");
    fs::rename(pending, ready);
    captured_.clear();
    return ready;
}

bool writeBmp(const std::filesystem::path& file, const Picture& picture) {
    if (picture.width <= 0 || picture.height <= 0 || picture.rgba.size() < size_t(picture.width) * size_t(picture.height))
        return false;
    const int step = std::max(1, std::max((picture.width + 853) / 854, (picture.height + 479) / 480));
    const int w = picture.width / step, h = picture.height / step;
    if (!w || !h) return false;
    const uint32_t row = (uint32_t(w) * 3 + 3) & ~3u, size = row * uint32_t(h);
    std::vector<uint8_t> out(54 + size_t(size), 0);
    auto put = [&](size_t at, uint32_t v, int bytes) { for (int i = 0; i < bytes; ++i) out[at + size_t(i)] = uint8_t(v >> (8 * i)); };
    out[0] = 'B';
    out[1] = 'M';
    put(2, uint32_t(out.size()), 4);
    put(10, 54, 4);
    put(14, 40, 4);
    put(18, uint32_t(w), 4);
    put(22, uint32_t(h), 4); // rows from the bottom up
    put(26, 1, 2);
    put(28, 24, 2);
    put(34, size, 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const uint32_t p = picture.rgba[size_t(y) * step * size_t(picture.width) + size_t(x) * step];
            uint8_t* to = &out[54 + size_t(h - 1 - y) * row + size_t(x) * 3];
            to[0] = uint8_t(p >> 16);
            to[1] = uint8_t(p >> 8);
            to[2] = uint8_t(p);
        }
    std::ofstream f(file, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()));
    f.close();
    return bool(f);
}

std::string hidePrivate(std::string text, const ReportLines& replacements) {
    auto matches = [&](size_t at, const std::string& what) {
        if (at + what.size() > text.size()) return false;
        for (size_t i = 0; i < what.size(); ++i) if (lower(text[at + i]) != lower(what[i])) return false;
        return true;
    };
    for (const auto& [from, to] : replacements) {
        if (from.empty()) continue;
        for (size_t at = 0; at < text.size();) {
            if (!matches(at, from)) { ++at; continue; }
            text.replace(at, from.size(), to);
            at += to.size();
        }
    }
    const std::string users = ":\\users\\";
    for (size_t at = 0; at < text.size(); ++at) {
        if (!matches(at, users)) continue;
        const size_t name = at + users.size();
        size_t end = name;
        while (end < text.size() && text[end] != '\\' && text[end] != '/' && text[end] != '"' && text[end] != '\n') ++end;
        text.replace(name, end - name, "<usuario>");
    }
    return text;
}

port::SectorRead MeteredDisc::read(uint32_t fad, uint32_t count, std::span<uint8_t> out) {
    const auto began = std::chrono::steady_clock::now();
    const auto result = below_.read(fad, count, out);
    microseconds += std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - began).count();
    sectors += result.sectors;
    if (count) lastSector = fad + count - 1;
    if (result.status != port::ReadStatus::Ok) ++failures;
    return result;
}

} // namespace ib::native
