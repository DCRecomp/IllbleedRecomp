// SPDX-License-Identifier: MIT
// IB05 validation host: hybrid boot of the generated USA image up to the
// first drawn frame, compared with a paired Flycast reference capture.
// Every input (entry capture, disc tracks, flash, reference frames and
// event log) is a private local file; nothing from the game is embedded.
#include "legacy/disc/gdi_disc.hpp"
#include "system/aica/aica.hpp"
#include "system/bus/boot_bus.hpp"
#include "system/firmware/boot_firmware.hpp"
#include "system/pvr/pvr_render.hpp"
#include "sh4/image.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using hh::sh4::Sh4State;
using ib::boot::BootBus;

namespace {
thread_local BootBus* activeBus = nullptr;

// Generated blocks do not report instruction counts; time advances by a
// fixed cost per executed block or interpreted instruction.
constexpr unsigned kBlockCycles = 20;
// The reference fade-in has completed this many fields after the first frame.
constexpr uint64_t kFollowFields = 180;
constexpr uint64_t kMaxFields = 400;
// Documented tolerances (docs/relatorios/IB05-RELATORIO.md).
constexpr int kMaxChannelDifference = 8;   // one step of the 5-bit framebuffer channels
constexpr double kMaxLitDifference = 0.05; // later frame, relative to the reference

void cacheOperation(Sh4State&, uint32_t address, uint32_t opcode) {
    if ((opcode & 0xf0ff) == 0x0083) activeBus->prefetch(address);
}

std::vector<uint8_t> readAll(const fs::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) throw std::runtime_error("cannot open " + path.string());
    std::vector<uint8_t> data(size_t(in.tellg()));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(data.data()), std::streamsize(data.size())))
        throw std::runtime_error("cannot read " + path.string());
    return data;
}

void readExact(const fs::path& path, void* dest, size_t size) {
    const auto data = readAll(path);
    if (data.size() != size) throw std::runtime_error("invalid capture size: " + path.string());
    std::copy(data.begin(), data.end(), static_cast<uint8_t*>(dest));
}

void writeFile(const fs::path& path, const void* data, size_t size) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.write(static_cast<const char*>(data), std::streamsize(size));
    out.close();
}

bool hasDelaySlot(uint16_t op) {
    const uint16_t low = op & 0xf0ff, high = op & 0xf000, cond = op & 0xff00;
    return op == 0x000b || op == 0x002b || low == 0x0003 || low == 0x0023 || low == 0x402b || low == 0x400b ||
           high == 0xa000 || high == 0xb000 || cond == 0x8d00 || cond == 0x8f00;
}

using GdbFields = std::array<uint32_t, 59>;

void restoreEntry(Sh4State& s, const fs::path& dir) {
    GdbFields r;
    readExact(dir / "start.regs", r.data(), sizeof(r));
    if (r[16] != 0xac010000 || !std::equal(r.begin(), r.begin()+8, r.begin()+43))
        throw std::runtime_error("expected a USA entry capture with bank 1 active");
    s.reset(r[16]);
    s.set_sr(r[22]);
    s.set_fpscr(r[24]);
    std::copy_n(r.begin(), 16, s.r);
    std::copy_n(r.begin()+25, 16, s.fr);
    std::copy_n(r.begin()+51, 8, s.rbank);
    s.pr=r[17]; s.gbr=r[18]; s.vbr=r[19];
    s.mach=r[20]; s.macl=r[21]; s.fpul=r[23]; s.ssr=r[41]; s.spc=r[42];
    s.on_cache = cacheOperation;
}

// Register writes that form the boot sequence. Interrupt acknowledges and
// per-field Maple polling repeat with timing, and the G2 suspend registers
// are toggled by the sound driver's polling; they are left out.
bool sequenceRegister(uint32_t a) {
    if (a == 0x005f6900 || a == 0x005f6908 || a == 0x005f6c04 || a == 0x005f6c18) return false;
    if (a == 0x005f781c || a == 0x005f783c || a == 0x005f785c || a == 0x005f787c) return false;
    return (a >= 0x005f6800 && a < 0x005fa000) || (a >= 0x00700000 && a < 0x00720000);
}
bool soundCommandDma(uint32_t a) { return a >= 0x005f7800 && a < 0x005f7820; }
using Write = std::pair<uint32_t, uint32_t>;

// Writes before the first STARTRENDER, split into the configuration sequence
// and the byte count moved by G2 channel 0 (sound commands). The reference
// log uses the observer layout <QIIIIQ (sequence, pc, kind, width, address, value).
void splitBoot(const std::vector<Write>& writes, std::vector<Write>& config, uint64_t& soundBytes) {
    for (const auto& [a, v] : writes) {
        if (a == 0x005f8014) break;
        if (soundCommandDma(a)) { if (a == 0x005f7808) soundBytes += v & 0x7fffffff; }
        else config.emplace_back(a, v);
    }
}
std::vector<Write> referenceWrites(const fs::path& path) {
    const auto data = readAll(path);
    std::vector<Write> out;
    for (size_t o = 0; o + 32 <= data.size(); o += 32) {
        uint32_t kind, address, value;
        std::copy_n(&data[o + 12], 4, reinterpret_cast<uint8_t*>(&kind));
        std::copy_n(&data[o + 20], 4, reinterpret_cast<uint8_t*>(&address));
        std::copy_n(&data[o + 24], 4, reinterpret_cast<uint8_t*>(&value));
        address &= 0x1fffffff;
        if (kind == 2 && sequenceRegister(address)) out.emplace_back(address, value);
        if (kind == 2 && address == 0x005f8014) break;
    }
    return out;
}

struct FrameCheck { int maxDifference = 0; size_t lit = 0, referenceLit = 0; bool sameBox = false, sameSize = false; };
FrameCheck compare(const std::vector<uint32_t>& native, const std::vector<uint8_t>& reference) {
    FrameCheck c;
    c.sameSize = native.size() * 4 == reference.size();
    if (!c.sameSize) return c;
    int box[2][4] = {{1 << 30, 1 << 30, -1, -1}, {1 << 30, 1 << 30, -1, -1}};
    for (size_t i = 0; i < native.size(); ++i) {
        const int x = int(i % 640), y = int(i / 640);
        bool lit[2] = {false, false};
        for (int ch = 0; ch < 3; ++ch) {
            const int a = int((native[i] >> (8 * ch)) & 255), b = reference[4 * i + size_t(ch)];
            c.maxDifference = std::max(c.maxDifference, std::abs(a - b));
            lit[0] |= a != 0;
            lit[1] |= b != 0;
        }
        for (int k = 0; k < 2; ++k) {
            if (!lit[k]) continue;
            box[k][0] = std::min(box[k][0], x); box[k][1] = std::min(box[k][1], y);
            box[k][2] = std::max(box[k][2], x); box[k][3] = std::max(box[k][3], y);
        }
        c.lit += lit[0];
        c.referenceLit += lit[1];
    }
    c.sameBox = std::equal(box[0], box[0] + 4, box[1]);
    return c;
}
}

int main(int argc, char** argv) {
    Sh4State state;
    uint64_t blocks = 0, interpreted = 0;
    std::set<uint32_t> interpretedPcs;
    std::array<uint32_t, 16> recent{};
    try {
        if (argc != 5)
            throw std::runtime_error("usage: ib_us_first_frame REFERENCE_DIR GDI FLASH OUTPUT_DIR");
        const fs::path reference = argv[1], output = argv[4];
        fs::create_directories(output);
        BootBus bus;
        ib::aica::Aica aica(bus.soundRam);
        bus.soundCpu = &aica;
        ib::legacy::BootFirmware firmware;
        ib::legacy::mountGdi(firmware, argv[2]);
        firmware.loadFlash(argv[3]);
        readExact(reference / "start.ram", bus.ram.data(), bus.ram.size());
        {
            auto pvr = readAll(reference / "start.pvr");
            if (pvr.size() < 0x2000) throw std::runtime_error("invalid PVR register capture");
            std::vector<uint32_t> words(0x2000 / 4);
            std::copy_n(pvr.begin(), 0x2000, reinterpret_cast<uint8_t*>(words.data()));
            bus.restorePvrRegisters(words.data(), words.size());
        }
        restoreEntry(state, reference);
        activeBus = &bus;

        std::vector<Write> writes;
        bus.onAccess = [&](unsigned kind, unsigned, uint32_t address, uint32_t value) {
            address &= 0x1fffffff;
            if (kind == 2 && sequenceRegister(address) && bus.renders == 0) writes.emplace_back(address, value);
        };
        std::ofstream frames(output / "frames.tsv", std::ios::trunc);
        frames << "field\tblocks\tpc\tvisible\twidth\theight\tfirstRGBA\tdifferent\trenders\n";
        std::ofstream renders(output / "renders.tsv", std::ios::trunc);
        renders << "render\tfield\twidth\theight\ttriangles\tculled\tunsupportedTextures\tfogTable\tsortedTranslucent\n";
        bool wasBlank = false, done = false;
        uint64_t firstField = 0;
        std::vector<uint32_t> first, later;
        bus.onRender = [&](const ib::pvr::RenderStats& r) {
            renders << bus.renders << '\t' << bus.fields << '\t' << r.width << '\t' << r.height << '\t' << r.triangles
                    << '\t' << r.culled << '\t' << r.unsupportedTextures << '\t' << r.fogTable << '\t'
                    << r.sortedTranslucent << '\n';
        };
        bus.onVblank = [&](bool odd) {
            std::vector<uint32_t> pixels;
            int w = 0, h = 0;
            const bool visible = ib::pvr::readFramebuffer([&](uint32_t r) { return bus.reg(r); }, bus.vram, odd, pixels, w, h);
            uint32_t firstPixel = 0, different = 0;
            if (visible && !pixels.empty()) {
                firstPixel = pixels[0];
                for (auto px : pixels) different += px != firstPixel;
            }
            frames << bus.fields << '\t' << blocks << '\t' << std::hex << state.pc << std::dec << '\t' << visible << '\t'
                   << w << '\t' << h << '\t' << std::hex << firstPixel << std::dec << '\t' << different << '\t'
                   << bus.renders << '\n';
            // Same detection as the reference observer: the first visible frame
            // with content after the game has blanked the output.
            const bool touched = bus.videoWrites + bus.vramWrites > 0;
            if (touched && (!visible || !different)) wasBlank = true;
            if (firstField && bus.fields == firstField + kFollowFields) {
                later = std::move(pixels);
                done = true;
            } else if (visible && touched && different && wasBlank && !firstField) {
                first = std::move(pixels);
                firstField = bus.fields;
            }
        };
        for (; !done; ++blocks) {
            recent[blocks % recent.size()] = state.pc;
            if (bus.fields >= kMaxFields + (firstField ? kFollowFields : 0))
                throw std::runtime_error("field budget exceeded before the first drawn frame");
            const auto base = (state.pc & 0xe0000000u) | 0x0c010000u;
            if (!ib::image::runBlock(state, bus, base) && !firmware.dispatch(state, bus)) {
                // Code copied to RAM outside the compiled image (the interrupt
                // vectors) runs on the IB03 interpreter. Interrupts are not
                // accepted between a branch and its delay slot.
                auto step = state.step(bus);
                interpretedPcs.insert(step.addr);
                ++interpreted;
                if (!step.illegal && hasDelaySlot(step.opcode)) {
                    step = state.step(bus);
                    interpretedPcs.insert(step.addr);
                    ++interpreted;
                }
                if (step.illegal) throw std::runtime_error("illegal instruction outside the compiled image");
            }
            bus.tick(state, kBlockCycles);
            firmware.advance(bus, kBlockCycles);
        }
        writeFile(output / "first.rgba", first.data(), first.size() * 4);
        writeFile(output / "later.rgba", later.data(), later.size() * 4);

        const auto firstCheck = compare(first, readAll(reference / "first-content.rgba"));
        const auto laterCheck = compare(later, readAll(reference / "content-180.rgba"));
        std::vector<Write> nativeConfig, referenceConfig;
        uint64_t nativeSound = 0, referenceSound = 0;
        splitBoot(writes, nativeConfig, nativeSound);
        splitBoot(referenceWrites(reference / "events.bin"), referenceConfig, referenceSound);
        size_t sameWrites = 0;
        while (sameWrites < std::min(nativeConfig.size(), referenceConfig.size()) &&
               nativeConfig[sameWrites] == referenceConfig[sameWrites]) ++sameWrites;
        const double litDelta = laterCheck.referenceLit
            ? std::abs(double(laterCheck.lit) - double(laterCheck.referenceLit)) / double(laterCheck.referenceLit) : 1.0;
        const bool sequenceOk = !nativeConfig.empty() && nativeConfig == referenceConfig && nativeSound == referenceSound;
        const bool firstOk = firstCheck.sameSize && firstCheck.maxDifference <= kMaxChannelDifference;
        const bool laterOk = laterCheck.sameSize && laterCheck.maxDifference <= kMaxChannelDifference &&
                             laterCheck.sameBox && litDelta <= kMaxLitDifference;

        std::ostringstream summary;
        summary << "first_field=" << firstField << "\nblocks=" << blocks << "\nrenders=" << bus.renders
                << "\ninterpreted_instructions=" << interpreted << "\ninterpreted_addresses=" << interpretedPcs.size()
                << "\narm_instructions=" << aica.cpu().instructions << "\narm_undefined=" << aica.cpu().undefined
                << "\nboot_writes native=" << nativeConfig.size() << " reference=" << referenceConfig.size()
                << " identical_prefix=" << sameWrites << "\nsound_command_bytes native=" << nativeSound
                << " reference=" << referenceSound
                << "\nfirst_frame max_difference=" << firstCheck.maxDifference << " lit=" << firstCheck.lit
                << " reference_lit=" << firstCheck.referenceLit << " same_box=" << firstCheck.sameBox
                << "\nlater_frame max_difference=" << laterCheck.maxDifference << " lit=" << laterCheck.lit
                << " reference_lit=" << laterCheck.referenceLit << " same_box=" << laterCheck.sameBox
                << "\nresult sequence=" << (sequenceOk ? "ok" : "FAIL") << " first=" << (firstOk ? "ok" : "FAIL")
                << " later=" << (laterOk ? "ok" : "FAIL") << '\n';
        const auto text = summary.str();
        writeFile(output / "summary.txt", text.data(), text.size());
        std::cout << text;
        return sequenceOk && firstOk && laterOk ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << error.what() << " at PC=" << std::hex << state.pc << " PR=" << state.pr
                  << " SR=" << state.sr << " after " << std::dec << blocks << " blocks\nrecent:";
        for (size_t i = 0; i < recent.size(); ++i) std::cerr << ' ' << std::hex << recent[(blocks + 1 + i) % recent.size()];
        std::cerr << '\n';
        return 1;
    }
}
