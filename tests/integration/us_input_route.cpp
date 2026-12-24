// SPDX-License-Identifier: MIT
// IB06 validation host: plays an input route on the hybrid boot of the
// generated USA image and compares frames captured after given controller
// polls with the paired Flycast captures. Inputs are private local files;
// the route file is project data (buttons by poll index).
#include "ib/port/file_disc.hpp"
#include "ib/port/providers.hpp"
#include "compiled_inputs.hpp"
#ifdef IB_HAS_VULKAN
#include "ib/vulkan_backend.hpp"
#endif
#include <cstdlib>
#include "legacy/disc/gdi_disc.hpp"
#include "system/pvr/pvr_render.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {
struct Route {
    std::vector<std::pair<uint32_t, uint32_t>> buttons, stick;
    std::vector<uint32_t> captures;
    uint32_t every = 0;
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
        else if (word == "capture" && in >> a) r.captures.push_back(a);
        else if (word == "every" && in >> a) r.every = a; // periodic diagnostic shots
        else if (word == "max" && in >> a) {}              // reference-only setting
        else throw std::runtime_error("invalid route entry: " + word);
    }
    if (r.captures.empty()) throw std::runtime_error("route has no capture");
    return r;
}

std::vector<uint8_t> readAll(const fs::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) throw std::runtime_error("cannot open " + path.string());
    std::vector<uint8_t> data(size_t(in.tellg()));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(data.data()), std::streamsize(data.size()));
    return data;
}

void writeFile(const fs::path& path, const void* data, size_t size) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.write(static_cast<const char*>(data), std::streamsize(size));
}

struct Metrics { bool sameSize = false; double psnr = 0, meanDifference = 0, farPixels = 0; int maxDifference = 0; };
// Over RGB: PSNR, mean absolute difference, share of pixels with any channel
// more than 32 apart, and the largest channel difference.
Metrics measure(const std::vector<uint32_t>& native, const std::vector<uint8_t>& reference) {
    Metrics m;
    m.sameSize = native.size() * 4 == reference.size() && !native.empty();
    if (!m.sameSize) return m;
    double squared = 0, absolute = 0;
    size_t far = 0;
    for (size_t i = 0; i < native.size(); ++i) {
        int worst = 0;
        for (int ch = 0; ch < 3; ++ch) {
            const int d = int((native[i] >> (8 * ch)) & 255) - int(reference[4 * i + size_t(ch)]);
            squared += double(d) * d;
            absolute += std::abs(d);
            worst = std::max(worst, std::abs(d));
        }
        m.maxDifference = std::max(m.maxDifference, worst);
        far += worst > 32;
    }
    const double samples = double(native.size()) * 3;
    m.meanDifference = absolute / samples;
    m.farPixels = double(far) / double(native.size());
    m.psnr = squared == 0 ? 99.0 : 10 * std::log10(255.0 * 255.0 / (squared / samples));
    return m;
}

struct Capture { std::vector<uint32_t> pixels; uint32_t width = 0, height = 0; };
// A picture drawn at `scale` times the size, back at the size of the references: the mean of each square.
std::vector<uint32_t> reduced(const Capture& c, uint32_t scale) {
    if (scale < 2 || c.width % scale || c.height % scale) return c.pixels;
    const uint32_t width = c.width / scale, height = c.height / scale;
    std::vector<uint32_t> out(size_t(width) * height);
    for (uint32_t y = 0; y < height; ++y)
        for (uint32_t x = 0; x < width; ++x) {
            std::array<uint32_t, 4> sum{};
            for (uint32_t v = 0; v < scale; ++v)
                for (uint32_t u = 0; u < scale; ++u)
                    for (uint32_t ch = 0; ch < 4; ++ch)
                        sum[ch] += c.pixels[size_t(y * scale + v) * c.width + x * scale + u] >> (8 * ch) & 255;
            for (uint32_t ch = 0; ch < 4; ++ch)
                out[size_t(y) * width + x] |= (sum[ch] + scale * scale / 2) / (scale * scale) << (8 * ch);
        }
    return out;
}
}

// Captures the fields that follow the requested polls (IB07 frame boundary).
class RouteFrames final : public ib::port::FrameSink {
public:
    RouteFrames(const fs::path& out, const uint32_t& polls, uint32_t& pending, uint32_t every)
        : out_(out), polls_(polls), pending_(pending), every_(every), log_(out / "frames.tsv", std::ios::trunc) {
        log_ << "field\tpolls\tvisible\twidth\theight\n";
    }
    void present(const ib::port::FrameView& f) override {
        const bool visible = !f.rgba.empty();
        if (every_ && visible && f.field % every_ == 0) {
            char name[64];
            std::snprintf(name, sizeof name, "shot_%05llu_p%06u.rgba", static_cast<unsigned long long>(f.field), polls_);
            writeFile(out_ / name, f.rgba.data(), f.rgba.size() * 4);
        }
        log_ << f.field << '\t' << polls_ << '\t' << visible << '\t' << f.width << '\t' << f.height << '\n';
        if (pending_ && visible) {
            captured[pending_] = {{f.rgba.begin(), f.rgba.end()}, uint32_t(f.width), uint32_t(f.height)};
            pending_ = 0;
        }
    }
    std::map<uint32_t, Capture> captured;

private:
    fs::path out_;
    const uint32_t& polls_;
    uint32_t& pending_;
    uint32_t every_;
    std::ofstream log_;
};

std::string stats(const char* name, const ib::port::BoundaryStats& s, const char* unit) {
    std::ostringstream o;
    o << name << " calls=" << s.calls << ' ' << unit << '=' << s.units << " host_ms=" << s.nanoseconds / 1000000
      << " failures=" << s.failures << " mismatches=" << s.mismatches << '\n';
    return o.str();
}

int main(int argc, char** argv) {
    if (argc != 6 && argc != 8) {
        std::cerr << "usage: ib_us_input_route REFERENCE_DIR ROUTE GDI FLASH OUTPUT_DIR [--shadow-gdi GDI | --shadow-files DIR]\n";
        return 2;
    }
    const fs::path reference = argv[1], output = argv[5];
    try {
        const Route route = readRoute(argv[2]);
        fs::create_directories(output);
        // Disc boundary: the GDI provider, optionally shadowed by a second extraction.
        ib::legacy::GdiDisc primary(argv[3]);
        std::unique_ptr<ib::port::DiscSource> secondary;
        std::unique_ptr<ib::port::ShadowDisc> shadow;
        if (argc == 8) {
            const std::string option = argv[6];
            if (option == "--shadow-gdi") secondary = std::make_unique<ib::legacy::GdiDisc>(argv[7]);
            else if (option == "--shadow-files")
                secondary = std::make_unique<ib::port::FileTreeDisc>(fs::path(argv[7]) / "files",
                                                                    ib::port::loadIndex(fs::path(argv[7]) / "disc.index"));
            else throw std::runtime_error("unknown option " + option);
            shadow = std::make_unique<ib::port::ShadowDisc>(primary, *secondary);
        }
        ib::port::MeteredDisc disc(shadow ? static_cast<ib::port::DiscSource&>(*shadow) : primary);
        ib::boot::HybridMachine::Inputs in{reference, argv[3], argv[4]};
        in.disc = &disc;
#ifdef IB_HAS_VULKAN
        ib::native::render::VulkanBackend vulkan; // outlives the machine
#endif
        ib::boot::HybridMachine m(withCompiledCode(in));
#ifdef IB_HAS_VULKAN
        const char* backendName = std::getenv("IB_RENDER_BACKEND");
        if (backendName && std::string(backendName) == "vulkan") {
            if (!vulkan.available()) throw std::runtime_error("Vulkan requested but unavailable");
            m.bus.renderBackend = &vulkan;
        }
#endif
        uint64_t fallbacks = 0;
        const char* usedBackend = "software";
        uint32_t polls = 0, pending = 0;
        // Controller boundary: the route as a pad provider.
        ib::port::FunctionPad script([&] {
            ++polls;
            uint32_t pressed = 0, stick = 0x8080;
            for (auto& [poll, mask] : route.buttons) if (poll <= polls) pressed = mask;
            for (auto& [poll, xy] : route.stick) if (poll <= polls) stick = xy;
            for (auto c : route.captures) if (c == polls) pending = c;
            ib::port::PadState st;
            st.buttons = uint16_t(pressed);
            st.stickX = uint8_t(stick);
            st.stickY = uint8_t(stick >> 8);
            return st;
        });
        ib::port::MeteredPad pad(script);
        m.bus.pad = &pad;
        m.bus.asyncRender = std::getenv("IB_ASYNC_RENDER") != nullptr;
        if (const char* scale = std::getenv("IB_RENDER_SCALE")) m.bus.renderScale = unsigned(std::atoi(scale));
        RouteFrames sink(output, polls, pending, route.every);
        ib::port::MeteredFrames frames(&sink);
        m.attachFrames(frames);
        std::ofstream renders(output / "renders.tsv", std::ios::trunc);
        renders << "render\tfield\tpolls\ttriangles\tculled\tunsupportedTextures\tfogTable\tsortedTranslucent\tmodifierVolumes\n";
        m.bus.onRender = [&](const ib::pvr::RenderStats& r) {
            fallbacks += r.fallbacks;
            usedBackend = r.backend;
            renders << m.bus.renders << '\t' << m.bus.fields << '\t' << polls << '\t' << r.triangles << '\t' << r.culled
                    << '\t' << r.unsupportedTextures << '\t' << r.fogTable << '\t' << r.sortedTranslucent << '\t'
                    << r.modifierVolumes << '\n';
        };
        constexpr uint64_t kMaxFields = 6000;
        while (sink.captured.size() < route.captures.size()) {
            if (m.bus.fields >= kMaxFields) throw std::runtime_error("field budget exceeded before the last capture");
            try { m.step(); } catch (const std::exception& e) { throw std::runtime_error(m.describe(e)); }
        }
        const auto& captured = sink.captured;
        std::ostringstream summary;
        summary << "fields=" << m.bus.fields << "\npolls=" << polls << "\nrenders=" << m.bus.renders
                << "\ninterpreted_instructions=" << m.interpreted << "\narm_instructions=" << m.aica.cpu().instructions
                << "\narm_interpreted=" << m.aica.cpu().interpreted << "\ncopied_blocks=" << m.copiedBlocks
                << "\nrender_seconds=" << m.bus.renderSeconds << "\nsound_seconds=" << m.bus.soundSeconds << '\n'
                << "render_backend=" << usedBackend << " fallbacks=" << fallbacks << '\n'
                << stats("boundary disc", disc.stats(), "sectors") << stats("boundary pad", pad.stats(), "changes")
                << stats("boundary frames", frames.stats(), "visible");
        if (shadow) summary << stats("boundary disc_shadow", shadow->stats(), "sectors");
        const bool shadowOk = !shadow || shadow->stats().mismatches == 0;
        // Documented tolerances (docs/relatorios/IB06-RELATORIO.md): per capture,
        // PSNR of at least 24 dB and at most 5% of pixels with a channel more
        // than 32 apart. Movement: every later capture must be at least 3 dB
        // closer to its own reference than to the reference of the first one.
        constexpr double kMinPsnr = 24.0, kMaxFar = 0.05, kMovement = 3.0;
        auto nameOf = [](uint32_t poll) {
            char name[48];
            std::snprintf(name, sizeof name, "capture_p%06u.rgba", poll);
            return std::string(name);
        };
        bool ok = true;
        const uint32_t firstPoll = captured.begin()->first;
        const auto firstReference = readAll(reference / nameOf(firstPoll));
        const uint32_t scale = std::max(1u, m.bus.renderScale.load());
        for (const auto& [poll, shown] : captured) {
            writeFile(output / nameOf(poll), shown.pixels.data(), shown.pixels.size() * 4);
            const auto pixels = reduced(shown, scale);
            const auto mt = measure(pixels, readAll(reference / nameOf(poll)));
            // IB16: what reaches the window is the picture at the size asked for, not the console's.
            const bool size = shown.width == 640 * scale && shown.height == 478 * scale;
            bool pass = size && mt.sameSize && mt.psnr >= kMinPsnr && mt.farPixels <= kMaxFar;
            summary << "capture " << poll << ' ' << shown.width << 'x' << shown.height << (size ? "" : " WRONG_SIZE") << " psnr=" << mt.psnr << " mean=" << mt.meanDifference
                    << " far=" << mt.farPixels << " max=" << mt.maxDifference;
            if (poll != firstPoll) {
                const auto other = measure(pixels, firstReference);
                const bool moved = mt.psnr - other.psnr >= kMovement;
                pass = pass && moved;
                summary << " versus_first_reference_psnr=" << other.psnr << (moved ? "" : " NOT_MOVED");
            }
            ok = ok && pass;
            summary << (pass ? " ok" : " FAIL") << '\n';
        }
        // IB15: in the product configuration nothing runs on an interpreter.
        if (compiledRequested() && (m.interpreted || m.aica.cpu().interpreted || !m.copiedBlocks)) {
            summary << "compiled configuration reached an interpreter FAIL\n";
            ok = false;
        }
        summary << (ok && shadowOk ? "route ok\n" : "route FAILED\n");
        const auto text = summary.str();
        writeFile(output / "summary.txt", text.data(), text.size());
        std::cout << text;
        return ok && shadowOk ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
