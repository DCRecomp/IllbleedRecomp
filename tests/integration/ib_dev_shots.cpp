// SPDX-License-Identifier: MIT
// Development host, not a test: plays a route of buttons on the user's disc, in the product configuration, and saves the
// picture (640x480 RGBA) and the main RAM at the given reads of the controller. Used to look at a screen of the game and to
// find where the game keeps its state. pNNNNNN.txt is the drawing list of that picture, with its textures beside it.
// The output is private data of the disc: only under tmp/.
// IB_WIDE_SHOTS=1 also writes pNNNNNN.wide (854x480 RGBA): the same drawing as a 16:9 picture, by the software model (IB17.3).
// IB_SCENE=N puts scene N of the game's table (0-38) in the place of the first one after the title, to look at the ones
// that no route reaches. The game may not stand it: a scene that needs what comes before it can stop.
// IB_ROOM=HEX puts another room in the place of the park, the first one of a new game: stage in the second byte (0 HB, 1 HC,
// 2 HS, 3 HT, 4 HK, 5 HM, 6 HH; with 1 in the third byte, 0 HZ, 1 HE and HP), place in that table of the game in the low one.
// IB_STAGE=N (0-5) starts a new game in stage N of the game's table of start places instead of the park.
// IB_PLAYER_RULES=1 runs with the rules of the player's game: a device access outside the native services is served.
// IB_FILES=1 lists the files that the game opens (0x8c0d41ca is its open function).
// IB_NO_RAM=1 does not write the RAM; IB_LISTS=1 leaves the pictures black, for many drawing lists in a row.
// IB_OPTIONS_LINE=1 draws with Vulkan and adds the PC SETTINGS line to the OPTIONS screen (IB17.2).
// usage: ib_dev_shots ENTRY_DIR ROUTE GDI FLASH OUTPUT_DIR POLL[,POLL...]
#include "compiled_inputs.hpp"
#include "render_list_file.hpp"
#include "system/pvr/wide_picture.hpp"
#include "legacy/disc/gdi_disc.hpp"
#include "ib/port/providers.hpp"
#include "ib/port/session.hpp"
#ifdef IB_HAS_VULKAN
#include "ib/options_line.hpp"
#include "ib/vulkan_backend.hpp"
#endif
#include "system/pvr/pvr_render.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;

namespace {
class Shots final : public ib::port::FrameSink {
public:
    Shots(fs::path out, const std::vector<uint8_t>& ram) : out_(std::move(out)), ram_(ram) {}
    void present(const ib::port::FrameView& f) override {
        if (!pending || f.rgba.empty()) return;
        char name[32];
        std::snprintf(name, sizeof name, "p%06u", unsigned(pending));
        write(out_ / (std::string(name) + ".rgba"), f.rgba.data(), f.rgba.size() * 4);
        if (!std::getenv("IB_NO_RAM")) write(out_ / (std::string(name) + ".ram"), ram_.data(), ram_.size());
        pending = 0;
    }
    uint64_t pending = 0, pendingList = 0; // the read whose picture and whose drawing list are still to come

    // The picture asked for can be one that was drawn a few reads before.
    bool near() const { return !std::getenv("IB_LISTS") && (pending || soon); }
    bool soon = false;

    void list(const ib::native::render::RenderList& l) {
        char name[32];
        std::snprintf(name, sizeof name, "p%06u", unsigned(pendingList));
        pendingList = 0;
        if (std::getenv("IB_LIST_FILES")) ib::test::saveList(out_ / (std::string(name) + ".list"), l);
        std::ofstream o(out_ / (std::string(name) + ".txt"), std::ios::trunc);
        for (size_t i = 0; i < l.textures.size(); ++i) {
            const auto& t = *l.textures[i];
            char key[24];
            std::snprintf(key, sizeof key, "%016llx", static_cast<unsigned long long>(t.key));
            o << "texture " << i << ' ' << t.width << 'x' << t.height << ' ' << key << '\n';
            write(out_ / ("tex_" + std::string(key) + "_" + std::to_string(t.width) + "x" + std::to_string(t.height) + ".argb"),
                  t.levels[0].data(), t.levels[0].size() * 4);
        }
        for (size_t i = 0; i < l.draws.size(); ++i) {
            const auto& d = l.draws[i];
            const auto& st = d.state;
            o << "draw " << i << " list=" << int(st.list) << " tex=" << st.texture << " blend=" << int(st.srcFactor) << ',' << int(st.dstFactor)
              << " shading=" << int(st.shading) << " depth=" << int(st.depthMode) << " offset=" << st.offset << " linear=" << st.linear << '\n';
            for (uint32_t v = d.first; v < d.first + d.count; ++v) {
                const auto& p = l.vertices[v];
                char line[160];
                std::snprintf(line, sizeof line, "  %9.3f %9.3f %9.6f  uv %8.5f %8.5f  %08x %08x\n", p.x, p.y, p.z, p.u, p.v, p.base, p.offset);
                o << line;
            }
        }
    }

    void wide(const ib::pvr::DisplayList& l, const ib::pvr::RegisterRead& reg, const std::vector<uint8_t>& vram, uint64_t poll) {
        std::vector<uint32_t> native, px;
        ib::pvr::renderPixels(l, reg, vram, nullptr, native, {}, &px, {}, ib::pvr::kWideSide);
        char name[32];
        std::snprintf(name, sizeof name, "p%06u.wide", unsigned(poll));
        write(out_ / name, px.data(), px.size() * 4);
    }

private:
    static void write(const fs::path& path, const void* data, size_t size) {
        std::ofstream o(path, std::ios::binary | std::ios::trunc);
        o.write(static_cast<const char*>(data), std::streamsize(size));
        if (!o) throw std::runtime_error("cannot write " + path.string());
    }
    fs::path out_;
    const std::vector<uint8_t>& ram_;
};
}

// Only the pictures that somebody will look at are drawn; the others are left black.
class OnlyWanted final : public ib::native::render::Backend {
public:
    explicit OnlyWanted(const Shots& shots) : shots_(shots) {}
    const char* name() const override { return "none"; }
    bool render(const ib::native::render::RenderList& l, std::vector<uint32_t>& p) override {
        if (shots_.near()) return false; // the software model draws it
        p.assign(size_t(l.frame.width) * l.frame.height, 0xff000000u);
        return true;
    }
private:
    const Shots& shots_;
};

int main(int argc, char** argv) {
    if (argc != 7) {
        std::cerr << "usage: ib_dev_shots ENTRY_DIR ROUTE GDI FLASH OUTPUT_DIR POLL[,POLL...]\n";
        return 2;
    }
    try {
        const auto route = ib::port::readRoute(argv[2]);
        std::set<uint64_t> at;
        std::stringstream list(argv[6]);
        for (std::string item; std::getline(list, item, ',');) at.insert(std::stoull(item));
        if (at.empty()) throw std::runtime_error("no reads given");
        fs::create_directories(argv[5]);
        ib::legacy::GdiDisc disc(argv[3]);
        ib::boot::HybridMachine::Inputs in{argv[1], {}, argv[4]};
        in.disc = &disc;
#ifdef IB_HAS_VULKAN
        ib::native::render::VulkanBackend vulkan; // both outlive the machine
        ib::native::OptionsLine line;
#endif
        const bool withLine = std::getenv("IB_OPTIONS_LINE") != nullptr;
        auto inputs = withCompiledCode(in);
        if (std::getenv("IB_PLAYER_RULES")) inputs.strictContract = false;
        ib::boot::HybridMachine m(std::move(inputs));
        if (withLine) {
#ifdef IB_HAS_VULKAN
            if (!vulkan.available()) throw std::runtime_error("IB_OPTIONS_LINE needs Vulkan");
            m.bus.renderBackend = &vulkan;
            m.bus.editRender = [&]() -> ib::pvr::RenderEdit {
                return [&line, look = line.look()](ib::native::render::RenderList& l) { line.shown(ib::native::OptionsLine::draw(l, look)); };
            };
#else
            throw std::runtime_error("IB_OPTIONS_LINE needs a build with Vulkan");
#endif
        }
        Shots shots(argv[5], m.bus.ram);
        OnlyWanted wanted(shots);
        if (!withLine) m.bus.renderBackend = &wanted;
        uint64_t polls = 0;
        ib::port::FunctionPad pad([&] {
            const auto next = at.lower_bound(polls + 1);
            shots.soon = next != at.end() && *next <= polls + 8;
            if (at.contains(++polls)) shots.pending = shots.pendingList = polls;
            auto state = route.at(polls);
#ifdef IB_HAS_VULKAN
            if (withLine) state = line.filter(state, ib::native::OptionsLine::screenIn(m.bus.ram));
            if (line.takeOpen()) std::cout << "PC SETTINGS opened at " << polls << '\n';
#endif
            return state;
        });
        m.bus.pad = &pad;
        m.attachFrames(shots);
        m.bus.onDisplayList = [&](const ib::pvr::DisplayList& l) {
            if (shots.pendingList && std::getenv("IB_WIDE_SHOTS"))
                shots.wide(l, [&](uint32_t r) { return m.bus.reg(r); }, m.bus.vram, shots.pendingList);
            if (shots.pendingList) {
                const auto draw = std::getenv("IB_WIDE_SHOTS") ? ib::pvr::widened(l, ib::pvr::kWideSide) : l;
                shots.list(ib::pvr::buildRenderList(draw, [&](uint32_t r) { return m.bus.reg(r); }, m.bus.vram));
            }
        };
        const bool files = std::getenv("IB_FILES") != nullptr;
        constexpr uint32_t kRoom = 0x8c1a3968, kPark = 0x10000;
        const char* place = std::getenv("IB_ROOM");
        const uint32_t room = place ? uint32_t(std::stoul(place, nullptr, 16)) : kPark;
        // The table of start places: 8 words for each one (names, x, y, z, turn, room, two more); the park is number 6.
        constexpr uint32_t kStarts = 0x8c0bbd60, kStartSize = 32;
        const char* stage = std::getenv("IB_STAGE");
        int start = stage ? std::atoi(stage) : -1;
        const char* number = std::getenv("IB_SCENE");
        int scene = number ? std::atoi(number) : -1;
        while (polls < *at.rbegin() || shots.pending || shots.pendingList) {
            if (scene >= 0 && polls > 600 && m.bus.read32(0x8c1a41ec) == 4 && m.bus.read32(0x8c1af634) == 1) {
                m.bus.write32(0x8c1a41ec, uint32_t(scene));
                std::cout << "scene " << scene << " at " << polls << '\n';
                scene = -1;
            }
            if (start >= 0 && polls > 600) {
                for (uint32_t k = 0; k < kStartSize; k += 4)
                    m.bus.write32(kStarts + 6 * kStartSize + k, m.bus.read32(kStarts + uint32_t(start) * kStartSize + k));
                std::cout << "stage " << start << " at " << polls << '\n';
                start = -1;
            }
            if (room != kPark && m.bus.read32(kRoom) == kPark) {
                m.bus.write32(kRoom, room);
                std::cout << "room " << std::hex << room << std::dec << " at " << polls << '\n';
            }
            if (files && m.state.pc == 0x8c0d41ca) {
                std::string name;
                for (uint32_t a = m.state.r[4]; const char c = char(m.bus.read8(a)); ++a) name += c;
                std::cout << "open " << name << " at " << polls << '\n';
            }
            try { m.step(); } catch (const std::exception& e) { throw std::runtime_error(m.describe(e)); }
        }
        for (const auto& o : m.outsideAccesses)
            std::cout << "outside " << std::hex << o.block << ' ' << (o.access.writing ? "write " : "read ") << o.access.address << std::dec << '\n';
        std::cout << "fields=" << m.bus.fields << " polls=" << polls << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "ib_dev_shots failed: " << e.what() << '\n';
        return 1;
    }
}
