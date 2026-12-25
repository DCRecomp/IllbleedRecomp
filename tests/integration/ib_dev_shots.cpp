// SPDX-License-Identifier: MIT
// Development host, not a test: plays a route of buttons on the user's disc, in the product configuration, and saves the
// picture (640x480 RGBA) and the main RAM at the given reads of the controller. Used to look at a screen of the game and to
// find where the game keeps its state. pNNNNNN.txt is the drawing list of that picture, with its textures beside it.
// The output is private data of the disc: only under tmp/.
// IB_OPTIONS_LINE=1 draws with Vulkan and adds the PC SETTINGS line to the OPTIONS screen (IB17.2).
// usage: ib_dev_shots ENTRY_DIR ROUTE GDI FLASH OUTPUT_DIR POLL[,POLL...]
#include "compiled_inputs.hpp"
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
        write(out_ / (std::string(name) + ".ram"), ram_.data(), ram_.size());
        pending = 0;
    }
    uint64_t pending = 0, pendingList = 0; // the read whose picture and whose drawing list are still to come

    void list(const ib::native::render::RenderList& l) {
        char name[32];
        std::snprintf(name, sizeof name, "p%06u", unsigned(pendingList));
        pendingList = 0;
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
        ib::boot::HybridMachine m(withCompiledCode(in));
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
        uint64_t polls = 0;
        ib::port::FunctionPad pad([&] {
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
            if (shots.pendingList)
                shots.list(ib::pvr::buildRenderList(l, [&](uint32_t r) { return m.bus.reg(r); }, m.bus.vram));
        };
        while (polls < *at.rbegin() || shots.pending || shots.pendingList) {
            try { m.step(); } catch (const std::exception& e) { throw std::runtime_error(m.describe(e)); }
        }
        std::cout << "fields=" << m.bus.fields << " polls=" << polls << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "ib_dev_shots failed: " << e.what() << '\n';
        return 1;
    }
}
