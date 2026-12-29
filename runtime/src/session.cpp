// SPDX-License-Identifier: MIT
#include "ib/port/session.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <iterator>
#include <stdexcept>
#include <string_view>

namespace ib::port {
namespace {
constexpr std::string_view kMagic = "ILLBLEED-GRAVACAO 1";
constexpr std::string_view kReasons[] = {"janela", "jogo", "erro"};

std::string hex(uint64_t v, int digits) {
    char b[20];
    std::snprintf(b, sizeof b, "%0*llx", digits, static_cast<unsigned long long>(v));
    return b;
}
// One line for the text of a mark or an error.
std::string oneLine(std::string text) {
    for (char& c : text) if (static_cast<unsigned char>(c) < 0x20) c = ' ';
    return text;
}

// The words of one line, read strictly: what does not fit is an error.
struct Line {
    std::string_view rest;
    std::string_view word() {
        const size_t n = std::min(rest.find(' '), rest.size());
        const auto w = rest.substr(0, n);
        rest.remove_prefix(std::min(n + 1, rest.size()));
        if (w.empty()) throw std::runtime_error("a value is missing");
        return w;
    }
    uint64_t number(int base, uint64_t limit) {
        const auto w = word();
        uint64_t v = 0;
        const auto r = std::from_chars(w.data(), w.data() + w.size(), v, base);
        if (r.ec != std::errc{} || r.ptr != w.data() + w.size() || v > limit) throw std::runtime_error("invalid number");
        return v;
    }
    uint64_t count() { return number(10, UINT64_MAX); }
    uint32_t crc() { return uint32_t(number(16, UINT32_MAX)); }
    void done() const { if (!rest.empty()) throw std::runtime_error("unexpected text"); }
};

void headerLine(SessionHeader& h, unsigned index, Line line) {
    static constexpr std::string_view names[] = {"versao", "relogio", "tempo", "disco", "flash", "cartao", "jogo"};
    if (line.word() != names[index]) throw std::runtime_error("expected \"" + std::string(names[index]) + "\"");
    switch (index) {
    case 0: h.version = line.word(); break;
    case 1: h.clock = uint32_t(line.number(10, UINT32_MAX)); break;
    case 2:
        h.blockCycles = unsigned(line.number(10, 1000000));
        h.idleCycles = unsigned(line.number(10, 100000000));
        break;
    case 3: h.disc = line.crc(); break;
    case 4: h.flash = line.crc(); break;
    case 5: h.card = line.crc(); break;
    default: break;
    }
    line.done();
}

void bodyLine(Session& s, Line line) {
    const auto kind = line.word();
    if (s.end) throw std::runtime_error("text after the end");
    if (kind == "i") {
        Session::Input in;
        in.poll = line.count();
        in.state.buttons = uint16_t(line.number(16, 0xffff));
        in.state.stickX = uint8_t(line.number(16, 0xff));
        in.state.stickY = uint8_t(line.number(16, 0xff));
        in.state.triggerL = uint8_t(line.number(16, 0xff));
        in.state.triggerR = uint8_t(line.number(16, 0xff));
        if (in.poll <= s.polls || (!s.inputs.empty() && in.poll <= s.inputs.back().poll)) throw std::runtime_error("input out of order");
        s.inputs.push_back(in);
    } else if (kind == "e") {
        const uint64_t field = line.count(), polls = line.count();
        const auto digests = line.word();
        if (digests.size() % 8 || field != s.digests.size() + digests.size() / 8) throw std::runtime_error("field count does not match");
        if (polls < s.polls || (!s.inputs.empty() && polls < s.inputs.back().poll)) throw std::runtime_error("poll count does not match");
        for (size_t i = 0; i < digests.size(); i += 8) s.digests.push_back(Line{digests.substr(i, 8)}.crc());
        s.polls = polls;
    } else if (kind == "s") {
        const uint64_t field = line.count();
        if (field != s.digests.size()) throw std::runtime_error("save out of place");
        s.saves.push_back({field, line.crc()});
    } else if (kind == "m") {
        const uint64_t field = line.count();
        if (field != s.digests.size()) throw std::runtime_error("mark out of place");
        s.marks.push_back({field, std::string(line.rest)});
        return;
    } else if (kind == "c") {
        Session::End e;
        e.fields = line.count();
        e.polls = line.count();
        e.card = line.crc();
        e.flash = line.crc();
        const auto reason = line.word();
        const auto* at = std::find(std::begin(kReasons), std::end(kReasons), reason);
        if (at == std::end(kReasons)) throw std::runtime_error("unknown end");
        e.reason = SessionEnd(at - std::begin(kReasons));
        e.text = line.rest;
        if (e.fields != s.digests.size() || e.polls < s.polls || (!s.inputs.empty() && e.polls < s.inputs.back().poll))
            throw std::runtime_error("the end does not match the session");
        s.end = e;
        return;
    } else throw std::runtime_error("unknown line");
    line.done();
}
} // namespace

Session readSession(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open the recording " + file.string());
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    Session s;
    // A computer that lost power can leave zeros after the last write.
    if (const size_t used = text.find_last_not_of('\0'); used == std::string::npos) text.clear();
    else if (used + 1 != text.size()) { text.resize(used + 1); s.torn = true; }
    size_t at = 0;
    for (unsigned number = 0; at < text.size() || number < 8; ++number) {
        const size_t stop = text.find('\n', at);
        if (stop == std::string::npos) {
            if (number < 8) throw std::runtime_error(file.filename().string() + ": the beginning of the recording is incomplete");
            s.torn = true;
            break;
        }
        std::string_view line(text.data() + at, stop - at);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        at = stop + 1;
        try {
            if (number == 0) { if (line != kMagic) throw std::runtime_error("not a recording of this version"); }
            else if (number < 8) headerLine(s.header, number - 1, {line});
            else if (number == 8 && line.starts_with("l ")) {
                Line language{line.substr(2)};
                s.header.language = language.word();
                s.header.texts = language.crc();
                language.done();
            }
            else bodyLine(s, {line});
        } catch (const std::exception& error) {
            throw std::runtime_error(file.filename().string() + ", line " + std::to_string(number + 1) + ": " + error.what());
        }
    }
    // Inputs after the last state line of an interrupted session belong to fields that were lost.
    if (!s.end) while (!s.inputs.empty() && s.inputs.back().poll > s.polls) s.inputs.pop_back();
    return s;
}

SessionWriter::SessionWriter(const std::filesystem::path& file, const SessionHeader& h) {
    if (std::filesystem::exists(file)) throw std::runtime_error("the recording already exists: " + file.string());
    out_.open(file, std::ios::binary);
    if (!out_) throw std::runtime_error("cannot create the recording " + file.string());
    text_ = std::string(kMagic) + "\nversao " + h.version + "\nrelogio " + std::to_string(h.clock) + "\ntempo " +
            std::to_string(h.blockCycles) + ' ' + std::to_string(h.idleCycles) + "\ndisco " + hex(h.disc, 8) + "\nflash " +
            hex(h.flash, 8) + "\ncartao " + hex(h.card, 8) + "\njogo\n";
    if (!h.language.empty()) text_ += "l " + h.language + ' ' + hex(h.texts, 8) + '\n';
    write();
}

void SessionWriter::write() {
    out_.write(text_.data(), std::streamsize(text_.size()));
    out_.flush(); // a game that stops loses at most the last second
    if (!out_) throw std::runtime_error("the recording could not be written (is the disk full?)");
    text_.clear();
}

void SessionWriter::poll(const PadState& state) {
    ++polls_;
    if (state == last_) return;
    last_ = state;
    text_ += "i " + std::to_string(polls_) + ' ' + hex(state.buttons, 4) + ' ' + hex(state.stickX, 2) + ' ' +
             hex(state.stickY, 2) + ' ' + hex(state.triggerL, 2) + ' ' + hex(state.triggerR, 2) + '\n';
}

void SessionWriter::states() {
    if (digests_.empty()) return;
    text_ += "e " + std::to_string(fields_) + ' ' + std::to_string(polls_) + ' ' + digests_ + '\n';
    digests_.clear();
}

void SessionWriter::field(uint32_t digest) {
    ++fields_;
    digests_ += hex(digest, 8);
    if (digests_.size() < 8 * Session::kFieldsPerLine) return;
    states();
    write();
}

void SessionWriter::save(uint32_t card) {
    states();
    text_ += "s " + std::to_string(fields_) + ' ' + hex(card, 8) + '\n';
    write();
}

void SessionWriter::mark(const std::string& text) {
    states();
    text_ += "m " + std::to_string(fields_) + ' ' + oneLine(text) + '\n';
    write();
}

void SessionWriter::end(SessionEnd reason, uint32_t card, uint32_t flash, const std::string& text) {
    if (ended_) throw std::runtime_error("the recording already ended");
    ended_ = true;
    states();
    text_ += "c " + std::to_string(fields_) + ' ' + std::to_string(polls_) + ' ' + hex(card, 8) + ' ' + hex(flash, 8) + ' ' +
             std::string(kReasons[size_t(reason)]) + (text.empty() ? "" : " " + oneLine(text)) + '\n';
    write();
}

PadState InputRoute::at(uint64_t poll) const {
    const auto next = std::upper_bound(inputs.begin(), inputs.end(), poll, [](uint64_t p, const Session::Input& i) { return p < i.poll; });
    return next == inputs.begin() ? PadState{} : std::prev(next)->state;
}

InputRoute readRoute(const std::filesystem::path& file) {
    std::ifstream in(file);
    if (!in) throw std::runtime_error("cannot open the route " + file.filename().string());
    struct Change { uint64_t poll; bool stick; uint32_t value; };
    std::vector<Change> changes;
    InputRoute route;
    for (std::string word; in >> word;) {
        if (word[0] == '#') { std::getline(in, word); continue; }
        uint64_t poll = 0;
        uint32_t value = 0;
        const bool stick = word == "stick", change = stick || word == "press";
        if (!change && word != "end" && word != "capture" && word != "every" && word != "max")
            throw std::runtime_error("invalid route entry: " + word);
        if (!(in >> poll) || (change && !(in >> std::hex >> value >> std::dec)) || value > 0xffff)
            throw std::runtime_error("invalid number in the route after: " + word);
        if (change) changes.push_back({poll, stick, value});
        else if (word == "end") route.end = poll;
    }
    std::stable_sort(changes.begin(), changes.end(), [](const Change& a, const Change& b) { return a.poll < b.poll; });
    PadState state;
    for (const auto& c : changes) {
        if (c.stick) { state.stickX = uint8_t(c.value); state.stickY = uint8_t(c.value >> 8); }
        else state.buttons = uint16_t(c.value);
        if (!route.inputs.empty() && route.inputs.back().poll == c.poll) route.inputs.back().state = state;
        else route.inputs.push_back({c.poll, state});
    }
    return route;
}

} // namespace ib::port
