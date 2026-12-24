// SPDX-License-Identifier: MIT
// IB16.2: what a session went through, without a disc: the union of two, the text and its refusals,
// the file kept for a session, and the routines found in an image written by hand.
#include "coverage_report.hpp"

#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using ib::boot::Coverage;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) { std::cerr << "FAILED: " << what << '\n'; ++failures; }
}
bool refused(const std::string& text) {
    try { Coverage::parse(text); } catch (const std::exception&) { return true; }
    return false;
}
std::string replaced(std::string s, const std::string& a, const std::string& b) {
    const size_t at = s.find(a);
    check(at != std::string::npos, "the text has " + a);
    return at == std::string::npos ? s : s.replace(at, a.size(), b);
}
std::string slurp(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
Coverage sample() {
    Coverage c;
    c.fields = 100;
    c.files["A/ONE.SFD"] = {10, {{0, 2}, {5, 5}}};
    c.files["A/TWO WORDS.ADX"] = {4, {}};
    c.files["EMPTY.BIN"] = {0, {}};
    c.scenes[0] = {"FORM000", 90};
    c.scenes[36] = {"FORM033", 0};
    c.services = {{1, 7}, {2, 0}};
    c.routines = {{0x8c010000u, true}, {0x8c010040u, false}};
    return c;
}
} // namespace

int main() {
    const auto one = sample();
    { // The union.
        auto two = sample();
        two.files["A/ONE.SFD"].read = {{3, 4}, {8, 9}};
        two.files["A/TWO WORDS.ADX"].read = {{0, 3}};
        two.scenes[36].fields = 5;
        two.routines[0x8c010040u] = true;
        two.services[2] = 1;
        auto both = one;
        both.add(two);
        using Parts = std::vector<std::pair<uint32_t, uint32_t>>;
        check(both.files["A/ONE.SFD"].read == Parts{{0, 5}, {8, 9}} && both.files["A/ONE.SFD"].seen() == 8, "the parts of a file are joined");
        check(both.files["A/TWO WORDS.ADX"].seen() == 4 && both.fields == 200 && both.scenes[0].fields == 180 && both.scenes[36].fields == 5 &&
                  both.routines[0x8c010040u] && both.services[1] == 14 && both.services[2] == 1, "the rest of the union");
        // Half an end in each session is not an end.
        Coverage disc, memory, whole;
        disc.end = {50, 0, 'A'};
        memory.end = {0, 60, 0};
        whole.end = {70, 80, 'B'};
        auto apart = disc;
        apart.add(memory);
        check(!apart.end.both(), "two halves are not the end");
        apart.add(whole);
        apart.add(disc);
        check(apart.end.both() && apart.end.which == 'B' && apart.end.disc == 70, "the session that had both is the end");
    }
    { // The text.
        const std::string text = one.text();
        check(Coverage::parse(text).text() == text, "written and read back");
        check(Coverage::parse(text).files.at("A/TWO WORDS.ADX").read.empty(), "a name with a space");
        for (size_t cut = 0; cut < text.size(); ++cut) if (!refused(text.substr(0, cut))) { check(false, "a text cut at " + std::to_string(cut)); break; }
        check(refused(text + "campos 1\n"), "text after the end");
        for (const auto& [a, b] : std::vector<std::pair<std::string, std::string>>{
                 {"0-2,5-5", "0-2,2-5"}, {"0-2,5-5", "0-2,5-10"}, {"0-2,5-5", "2-0"}, {"0-2,5-5", "0-2,"}, {"0-2,5-5", "0"}, {"rotina ", "rotin "}, {"campos 100", "campos x"}, {"fim 0 0 -", "fim 0 0"}})
            check(refused(replaced(text, a, b)), "refused: " + b);
    }
    { // The file of a session.
        const fs::path file = fs::path("coverage-test") / "cobertura" / "sessao_001.txt";
        fs::remove_all("coverage-test");
        const ib::app::CoverageKey key{std::string(64, 'a'), std::string(64, 'b')};
        check(!ib::app::readCoverage(file, key), "no file");
        ib::app::writeCoverage(file, key, sample());
        ib::app::writeCoverage(file, key, one); // over the one before
        const auto back = ib::app::readCoverage(file, key);
        check(back && back->text() == one.text(), "kept");
        check(!ib::app::readCoverage(file, {std::string(64, 'c'), key.program}) && !ib::app::readCoverage(file, {key.recording, std::string(64, 'c')}), "of another recording or program");
        const std::string text = slurp(file);
        auto spill = [&](const std::string& s) { std::ofstream(file, std::ios::binary | std::ios::trunc) << s; };
        spill(replaced(text, "campos 100", "campos 101"));
        check(!ib::app::readCoverage(file, key), "changed");
        for (size_t cut = 0; cut < text.size(); ++cut) {
            spill(text.substr(0, cut));
            if (ib::app::readCoverage(file, key)) { check(false, "a file cut at " + std::to_string(cut)); break; }
        }
    }
    { // Routines, in an image written by hand (base 0x8c010000).
        const std::vector<uint16_t> image = {
            0xd004, // 00 mov.l @(0x14),r0
            0x400b, // 02 jsr @r0                  -> 0x18, loaded from the constant
            0x0009, // 04
            0xb00f, // 06 bsr 0x28
            0x0009, // 08
            0x000b, // 0a rts
            0x0009, // 0c
            0xffff, // 0e data
            0x002c, 0x8c01, // 10 pointer to 0x2c: the beginning of a routine (push r14)
            0x0018, 0x8c01, // 14 constant: 0x18
            0x7001, // 18 add #1,r0
            0x000b, // 1a rts
            0x0009, // 1c
            0x0000, // 1e
            0x0032, 0x8c01, // 20 pointer to the middle of a routine
            0x0040, 0x8d01, // 24 pointer to outside
            0x000b, // 28 rts
            0x0009, // 2a
            0x2fe6, // 2c mov.l r14,@-r15
            0xe001, // 2e mov #1,r0
            0xa001, // 30 bra 0x36
            0x7001, // 32
            0x0009, // 34 never reached
            0x000b, // 36 rts
            0x6ef6, // 38 mov.l @r15+,r14
            0xffff, // 3a
        };
        const std::vector<uint32_t> expected = {0x8c010000u, 0x8c010018u, 0x8c010028u, 0x8c01002cu};
        const auto found = ib::boot::findRoutines(image.data(), uint32_t(image.size()), 0x8c010000);
        for (uint32_t a : found) if (found != expected) std::cerr << std::hex << "  " << a << '\n';
        check(found == expected, "the routines of the image");
        bool odd = false;
        try { ib::boot::findRoutines(image.data(), uint32_t(image.size()), 0x8c010002); } catch (const std::exception&) { odd = true; }
        check(odd, "a base that is not aligned is refused");
    }
    if (failures) return 1;
    std::cout << "coverage ok\n";
    return 0;
}
