// SPDX-License-Identifier: MIT
// IB11 host: plays a route with a memory card attached to port A. The card
// comes from the save store in SAVE_DIR and is saved back at the end. Prints
// the files on the card and, optionally, periodic frames.
#include "ib/port/providers.hpp"
#include "ib/save_store.hpp"
#include "system/machine/hybrid_machine.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {
struct Route {
    std::vector<std::pair<uint32_t, uint32_t>> buttons, stick;
    uint32_t every = 0, end = 0;
};
Route readRoute(const fs::path& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot open route");
    Route r;
    std::string w;
    uint32_t a, b;
    while (in >> w) {
        if (w == "press" && in >> a >> std::hex >> b >> std::dec) r.buttons.emplace_back(a, b);
        else if (w == "stick" && in >> a >> std::hex >> b >> std::dec) r.stick.emplace_back(a, b);
        else if (w == "every" && in >> a) r.every = a;
        else if (w == "end" && in >> a) r.end = a;
        else if ((w == "capture" || w == "max") && in >> a) {}
        else throw std::runtime_error("invalid route entry " + w);
    }
    if (!r.end) throw std::runtime_error("route needs 'end <poll>'");
    return r;
}

class Shots final : public ib::port::FrameSink {
public:
    Shots(fs::path out, uint32_t every, const uint32_t& polls) : out_(std::move(out)), every_(every), polls_(polls) {}
    void present(const ib::port::FrameView& f) override {
        if (!every_ || f.rgba.empty() || f.field % every_) return;
        char name[64];
        std::snprintf(name, sizeof name, "shot_%05llu_p%06u.rgba", static_cast<unsigned long long>(f.field), polls_);
        std::ofstream(out_ / name, std::ios::binary).write(reinterpret_cast<const char*>(f.rgba.data()), std::streamsize(f.rgba.size() * 4));
    }

private:
    fs::path out_;
    uint32_t every_;
    const uint32_t& polls_;
};

// Directory of a Visual Memory card: entries of 32 bytes in blocks 253..241.
std::vector<std::string> cardFiles(const std::vector<uint8_t>& f) {
    std::vector<std::string> out;
    for (int block = 253; block > 240; --block) {
        for (int e = 0; e < 16; ++e) {
            const uint8_t* d = &f[size_t(block) * 512 + size_t(e) * 32];
            if (d[0] != 0x33 && d[0] != 0xcc) continue;
            std::string name(reinterpret_cast<const char*>(d + 4), 12);
            out.push_back(name + " (" + std::to_string(d[0x18] | d[0x19] << 8) + " blocks)");
        }
    }
    return out;
}
}

int main(int argc, char** argv) {
    if (argc != 7) {
        std::cerr << "usage: ib_us_save_route ENTRY_CAPTURE ROUTE GDI FLASH SAVE_DIR OUTPUT_DIR\n";
        return 2;
    }
    try {
        const Route route = readRoute(argv[2]);
        const fs::path output = argv[6];
        fs::create_directories(output);
        ib::native::SaveStore store(argv[5], "vmu_a1", 0x31554d56 /* "VMU1" */, ib::boot::VmuDevice::kSize);
        auto loaded = store.load();
        ib::boot::VmuDevice vmu;
        if (!loaded.data.empty()) vmu.flash = loaded.data;
        const char* sources[] = {"current", "backup", "migrated", "fresh"};
        std::cout << "card loaded from " << sources[int(loaded.source)] << (loaded.note.empty() ? "" : " (" + loaded.note + ")")
                  << ", files before: " << cardFiles(vmu.flash).size() << '\n';
        ib::boot::HybridMachine m({argv[1], argv[3], argv[4]});
        m.bus.vmu = &vmu;
        uint32_t polls = 0;
        ib::port::FunctionPad pad([&] {
            ++polls;
            uint32_t pressed = 0, stick = 0x8080;
            for (auto& [p, mask] : route.buttons) if (p <= polls) pressed = mask;
            for (auto& [p, xy] : route.stick) if (p <= polls) stick = xy;
            ib::port::PadState s;
            s.buttons = uint16_t(pressed);
            s.stickX = uint8_t(stick);
            s.stickY = uint8_t(stick >> 8);
            return s;
        });
        m.bus.pad = &pad;
        Shots shots(output, route.every, polls);
        m.attachFrames(shots);
        while (polls < route.end) {
            if (m.bus.fields > 20000) throw std::runtime_error("field budget exceeded");
            try { m.step(); } catch (const std::exception& e) { throw std::runtime_error(m.describe(e)); }
        }
        const auto files = cardFiles(vmu.flash);
        std::cout << "fields=" << m.bus.fields << " block_reads=" << vmu.blockReads << " block_writes=" << vmu.blockWrites << " files=" << files.size() << '\n';
        for (const auto& f : files) std::cout << "  " << f << '\n';
        if (vmu.dirty) {
            if (const auto ec = store.save(vmu.flash)) throw std::runtime_error("save failed: " + ec.message());
            std::cout << "card saved\n";
        }
        // The game must find the card: it reads the system, FAT and directory blocks.
        return vmu.blockReads > 0 ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
