// SPDX-License-Identifier: MIT
// IB15 inventory probe (validation only): boots the USA disc the way
// Illbleed.exe does (firmware model, IP.BIN bootstrap, then the game), plays
// the IB06 route and records what the product still takes from the legacy
// providers: SH-4 code run by the interpreter, ARM7 code of the sound driver,
// firmware calls and device register accesses by region and by guest PC.
#include "compiled_inputs.hpp"
#include "system/aica/sound_driver.hpp"
#include "system/machine/hybrid_machine.hpp"
#include "sh4/image.hpp"
#include "legacy/disc/gdi_disc.hpp"
#include "ib/port/providers.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace fs = std::filesystem;

namespace {
struct Route {
    std::vector<std::pair<uint32_t, uint32_t>> buttons, stick;
    uint32_t last = 0;
};

Route readRoute(const fs::path& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot open route " + path.string());
    Route r;
    std::string word;
    while (in >> word) {
        uint32_t a = 0, b = 0;
        if (word == "press" && in >> a >> std::hex >> b >> std::dec) r.buttons.emplace_back(a, b);
        else if (word == "stick" && in >> a >> std::hex >> b >> std::dec) r.stick.emplace_back(a, b);
        else if ((word == "capture" || word == "every" || word == "max") && in >> a) {
            if (word == "capture") r.last = std::max(r.last, a);
        } else throw std::runtime_error("invalid route entry: " + word);
    }
    return r;
}

std::string hex(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "%08x", v);
    return b;
}

// Register block of a physical address, for the summary by region.
std::string region(uint32_t a) {
    const uint32_t p = a & 0x1fffffff;
    if (a >= 0xff000000) {
        const uint32_t m = a & 0xfff00000;
        switch (m) {
        case 0xff000000: return "sh4-ccn";
        case 0xff200000: return "sh4-ubc";
        case 0xff800000: return "sh4-bsc";
        case 0xffa00000: return "sh4-dmac";
        case 0xffc00000: return "sh4-cpg";
        case 0xffc80000: return "sh4-rtc";
        case 0xffd00000: return "sh4-intc";
        case 0xffd80000: return "sh4-tmu";
        case 0xffe00000: return "sh4-sci";
        case 0xffe80000: return "sh4-scif";
        default: return "sh4-p4-" + hex(m);
        }
    }
    if (p >= 0x00800000 && p < 0x01000000) return "sound-ram";
    if (p >> 26 == 1) return "vram";
    if (p >> 26 == 4) return "ta";
    if (p < 0x00200000) return "bios";
    if (p < 0x00220000) return "flash";
    if (p >= 0x005f6800 && p < 0x005f6900) return "holly-sb-dma";
    if (p >= 0x005f6900 && p < 0x005f6a00) return "holly-intc";
    if (p >= 0x005f6c00 && p < 0x005f6d00) return "maple";
    if (p >= 0x005f7000 && p < 0x005f7400) return "gdrom";
    if (p >= 0x005f7400 && p < 0x005f7800) return "g1";
    if (p >= 0x005f7800 && p < 0x005f7c00) return "g2";
    if (p >= 0x005f7c00 && p < 0x005f8000) return "pvr-if";
    if (p >= 0x005f8000 && p < 0x005fa000) return "pvr-regs";
    if (p >= 0x005f6800 && p < 0x005f8000) return "holly-sb";
    if (p >= 0x00700000 && p < 0x00710000) return "aica-regs";
    if (p >= 0x00710000 && p < 0x00710010) return "aica-rtc";
    return "area0-" + hex(p & 0xffff0000);
}
}

int main(int argc, char** argv) {
    if (argc != 5) {
        std::cerr << "usage: ib15_probe ROUTE GDI FLASH OUTPUT_DIR\n";
        return 2;
    }
    const fs::path output = argv[4];
    try {
        const Route route = readRoute(argv[1]);
        fs::create_directories(output);
        ib::legacy::GdiDisc disc(argv[2]);
        ib::boot::HybridMachine::Inputs in;
        in.gdi = argv[2];
        in.flash = argv[3];
        in.disc = &disc;
        // IB_COMPILED=1: the product configuration (compiled bootstrap, copies and sound driver).
        const bool compiled = std::getenv("IB_COMPILED") != nullptr;
        if (compiled) {
            in.bootstrap = {&ib::bootimage::runBlock, ib::bootimage::words, ib::bootimage::wordCount};
            in.codeCopies = ib::boot::usCodeCopies();
            in.soundDriver = &ib::sound::runDriver;
            in.sdk = &sdkForTests; // the SDK functions already in native C++ (IB15)
        }
        ib::boot::HybridMachine m(in);

        // SH-4 instructions run by the interpreter: PC, opcode at the first run, count, changes.
        struct Sh4Site { uint16_t first = 0; uint64_t count = 0, changed = 0; bool beforeEntry = false; };
        std::map<uint32_t, Sh4Site> sh4;
        bool entered = false;
        uint64_t entryField = 0;
        m.onInterpret = [&](uint32_t pc, uint16_t op) {
            auto [it, fresh] = sh4.try_emplace(pc);
            if (fresh) { it->second.first = op; it->second.beforeEntry = !entered; }
            else if (it->second.first != op) ++it->second.changed;
            ++it->second.count;
        };
        ib::aica::Arm7::Coverage arm;
        m.aica.cpu().coverage = &arm;

        // Register accesses: by register and by guest PC (block start).
        struct Access { uint64_t reads = 0, writes = 0; std::set<uint32_t> pcs; };
        std::map<uint32_t, Access> regs;
        // By function (IB15.5): every device access, including VRAM, TA and sound RAM, by
        // region, block start and caller (PR).
        struct Site { uint64_t reads = 0, writes = 0; };
        std::map<std::tuple<std::string, uint32_t, uint32_t>, Site> sites;
        std::map<std::pair<uint32_t, uint32_t>, Site> exact;
        m.bus.traceAll = true;
        m.bus.onAccess = [&](unsigned kind, unsigned, uint32_t address, uint32_t) {
            const uint32_t p = address & 0x1fffffff;
            const bool wide = address < 0xe0000000 && ((p >= 0x00800000 && p < 0x01000000) || p >> 26 == 1 || p >> 26 == 4);
            if (!wide) {
                auto& a = regs[p | (address >= 0xe0000000 ? 0xe0000000 : 0)];
                (kind == 1 ? a.reads : a.writes)++;
                if (a.pcs.size() < 12) a.pcs.insert(m.state.pc);
            }
            auto& f = sites[{region(address), m.state.pc, m.state.pr}];
            (kind == 1 ? f.reads : f.writes)++;
            // The exact instruction (probe build with IB_SITE) and the address it reached.
            auto& x = exact[{m.state.site, wide ? (address & 0xff000000u) : address}]; // memory areas: by area
            (kind == 1 ? x.reads : x.writes)++;
        };
        // Firmware calls: vector, function (r7 for GD-ROM, r4 for the others).
        std::map<std::string, uint64_t> calls;

        uint32_t polls = 0;
        ib::port::FunctionPad pad([&] {
            ++polls;
            uint32_t pressed = 0, stick = 0x8080;
            for (auto& [poll, mask] : route.buttons) if (poll <= polls) pressed = mask;
            for (auto& [poll, xy] : route.stick) if (poll <= polls) stick = xy;
            ib::port::PadState st;
            st.buttons = uint16_t(pressed);
            st.stickX = uint8_t(stick);
            st.stickY = uint8_t(stick >> 8);
            return st;
        });
        m.bus.pad = &pad;
        // Sound-RAM snapshots at each release of the sound CPU from reset.
        std::vector<std::pair<uint64_t, std::vector<uint8_t>>> armReleases;
        bool held = true;
        const uint32_t lastPoll = route.last + 200;
        while (polls < lastPoll && m.bus.fields < 8000) {
            if (!entered && m.state.pc == 0xac010000) { entered = true; entryField = m.bus.fields; }
            const uint32_t e = m.state.pc & 0x1fffffff;
            if (e >= 0x0c001000 && e <= 0x0c001008 && (e & 1) == 0) {
                const char* names[] = {"system", "?", "flash", "gdrom", "misc"};
                const unsigned v = (e - 0x0c001000) / 2;
                const uint32_t fn = v == 3 ? m.state.r[7] : m.state.r[4];
                std::string key = std::string(v < 5 ? names[v] : "?") + " fn=" + std::to_string(fn);
                if (v == 3 && fn == 0) key += " cmd=" + std::to_string(m.state.r[4]);
                if (v == 0 || v == 2) key += " r7=" + std::to_string(m.state.r[7]);
                ++calls[key];
            }
            try { m.step(); } catch (const std::exception& ex) { throw std::runtime_error(m.describe(ex)); }
            const bool running = m.aica.cpu().instructions > 0;
            if (held && running) {
                armReleases.emplace_back(m.bus.fields, m.bus.soundRam);
                held = false;
            }
        }

        std::ofstream sum(output / "summary.txt", std::ios::trunc);
        sum << "fields=" << m.bus.fields << " polls=" << polls << " entry_field=" << entryField << " blocks=" << m.blocks
            << " interpreted=" << m.interpreted << " arm_instructions=" << m.aica.cpu().instructions
            << " renders=" << m.bus.renders << " vram_writes=" << m.bus.vramWrites << '\n';
        // SH-4 interpreted ranges.
        sum << "\n[sh4-interpretado] pcs=" << sh4.size() << '\n';
        {
            std::ofstream out(output / "sh4_interpreted.tsv", std::ios::trunc);
            out << "pc\topcode\tcount\tchanged\tbefore_entry\n";
            uint32_t start = 0, prev = 0;
            uint64_t count = 0;
            bool before = false;
            auto flush = [&] {
                if (count) sum << "range " << hex(start) << "-" << hex(prev + 2) << " count=" << count
                               << (before ? " (bootstrap)" : "") << '\n';
            };
            for (auto& [pc, s] : sh4) {
                out << hex(pc) << '\t' << std::hex << s.first << std::dec << '\t' << s.count << '\t' << s.changed << '\t'
                    << s.beforeEntry << '\n';
                if (count && (pc - prev > 64 || s.beforeEntry != before)) { flush(); count = 0; }
                if (!count) { start = pc; before = s.beforeEntry; }
                prev = pc;
                count += s.count;
                if (s.changed) sum << "changed opcode at " << hex(pc) << " times=" << s.changed << '\n';
            }
            flush();
        }
        // ARM coverage.
        {
            sum << "\n[arm7] changed=" << arm.changed << '\n';
            uint32_t start = 0, prev = 0, words = 0;
            bool open = false;
            for (uint32_t i = 0; i < arm.seen.size(); ++i) {
                if (!arm.seen[i]) continue;
                if (open && i - prev > 64) { sum << "range " << hex(start * 4) << "-" << hex(prev * 4 + 4) << " words=" << words << '\n'; open = false; }
                if (!open) { start = i; words = 0; open = true; }
                prev = i;
                ++words;
            }
            if (open) sum << "range " << hex(start * 4) << "-" << hex(prev * 4 + 4) << " words=" << words << '\n';
            for (size_t k = 0; k < armReleases.size(); ++k) {
                std::ofstream(output / ("sound_ram_release" + std::to_string(k) + ".bin"), std::ios::binary)
                    .write(reinterpret_cast<const char*>(armReleases[k].second.data()), std::streamsize(armReleases[k].second.size()));
                sum << "release " << k << " field=" << armReleases[k].first << '\n';
            }
            std::ofstream(output / "sound_ram_end.bin", std::ios::binary)
                .write(reinterpret_cast<const char*>(m.bus.soundRam.data()), std::streamsize(m.bus.soundRam.size()));
        }
        // Firmware.
        sum << "\n[firmware]\n";
        for (auto& [k, n] : calls) sum << k << " count=" << n << '\n';
        // Registers by region.
        std::map<std::string, std::pair<uint64_t, uint64_t>> byRegion;
        std::ofstream rout(output / "registers.tsv", std::ios::trunc);
        rout << "address\tregion\treads\twrites\tpcs\n";
        for (auto& [a, s] : regs) {
            auto& r = byRegion[region(a)];
            r.first += s.reads;
            r.second += s.writes;
            rout << hex(a) << '\t' << region(a) << '\t' << s.reads << '\t' << s.writes << '\t';
            for (auto pc : s.pcs) rout << hex(pc) << ' ';
            rout << '\n';
        }
        {
            std::ofstream fout(output / "functions.tsv", std::ios::trunc);
            std::ofstream xout(output / "sites.tsv", std::ios::trunc);
            xout << "site\taddress\tregion\treads\twrites\n";
            for (auto& [k, v] : exact)
                xout << hex(k.first) << '\t' << hex(k.second) << '\t' << region(k.second) << '\t' << v.reads << '\t'
                     << v.writes << '\n';
            fout << "region\tblock\tcaller\treads\twrites\n";
            for (auto& [k, v] : sites)
                fout << std::get<0>(k) << '\t' << hex(std::get<1>(k)) << '\t' << hex(std::get<2>(k)) << '\t' << v.reads
                     << '\t' << v.writes << '\n';
        }
        sum << "\n[registradores]\n";
        for (auto& [r, n] : byRegion) sum << r << " reads=" << n.first << " writes=" << n.second << '\n';
        // RAM image at the end for the interpreted ranges (source search).
        std::ofstream(output / "ram_end.bin", std::ios::binary)
            .write(reinterpret_cast<const char*>(m.bus.ram.data()), std::streamsize(m.bus.ram.size()));
        std::cout << "probe ok\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "probe failed: " << e.what() << '\n';
        return 1;
    }
}
