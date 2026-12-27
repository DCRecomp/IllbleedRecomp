// SPDX-License-Identifier: MIT
// Performance host: plays an input route as fast as possible with the game's own
// configuration and reports the host time of each emulated field, by stretch of the
// route, plus a hash of the machine state (RAM, sound RAM, VRAM, registers and sound).
// The hash must not change when an optimisation only makes the code faster.
#include "ib/port/file_disc.hpp"
#include "ib/port/providers.hpp"
#include "ib/texture_packs.hpp"
#include "system/machine/hybrid_machine.hpp"
#ifdef IB_HAS_VULKAN
#include "ib/vulkan_backend.hpp"
#ifdef _WIN32
#define IB_PERF_WINDOW
#define NOMINMAX
#include <windows.h>
#include "ib/vulkan_present.hpp"
#endif
#endif
#ifdef IB_PERF_SAMPLER
#include "ib_perf_sampler.hpp" // local development aid, not part of the project
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {
struct Hash {
    uint64_t value = 0xcbf29ce484222325ull;
    void add(const void* data, size_t size) {
        const auto* p = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < size; ++i) value = (value ^ p[i]) * 0x100000001b3ull;
    }
};

class HashAudio final : public ib::port::AudioSink {
public:
    void play(const ib::port::AudioBlock& block) override {
        hash.add(block.stereo.data(), block.stereo.size() * sizeof(int16_t));
        frames += block.stereo.size() / 2;
    }
    Hash hash;
    uint64_t frames = 0;
};

class LastFrame final : public ib::port::FrameSink {
public:
    void present(const ib::port::FrameView& f) override {
        visible += !f.rgba.empty();
        large += f.width > 640;
        if (!keep || (f.content && f.content == content && rgba.size() == f.rgba.size())) return;
        rgba.assign(f.rgba.begin(), f.rgba.end()); // as the window of the game does
        width = f.width;
        height = f.height;
        content = f.content;
    }
    bool keep = false;
    uint64_t visible = 0, large = 0, content = 0;
    std::vector<uint32_t> rgba;
    int width = 0, height = 0;
};

#ifdef IB_PERF_WINDOW
// A real window of 1440x1080 with the presentation of the game.
struct Window {
    HWND handle = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"ib_us_perf_route", WS_POPUP | WS_VISIBLE, 0, 0, 1440, 1080, nullptr,
                                  nullptr, GetModuleHandleW(nullptr), nullptr);
    ib::native::VulkanPresenter presenter{handle, GetModuleHandleW(nullptr)};
    void show(const LastFrame& f) {
        for (MSG e; PeekMessageW(&e, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&e);
        if (!presenter.present(f.rgba.empty() ? nullptr : f.rgba.data(), uint32_t(f.width), uint32_t(f.height), f.content))
            throw std::runtime_error("the window could not show a picture");
    }
};
#endif

void report(const char* name, std::vector<double> ms) {
    if (ms.empty()) return;
    double sum = 0;
    size_t late = 0;
    for (double v : ms) { sum += v; late += v > 16.683; }
    std::sort(ms.begin(), ms.end());
    std::printf("%-12s fields=%5zu mean=%6.2f p50=%6.2f p95=%6.2f p99=%6.2f max=%6.2f over_16.7ms=%zu\n", name, ms.size(),
                sum / double(ms.size()), ms[ms.size() / 2], ms[ms.size() * 95 / 100], ms[ms.size() * 99 / 100], ms.back(), late);
}

// Host time of the texture replacements by picture.
void reportTextures(const char* name, std::vector<double> ms) {
    if (ms.empty()) return;
    double sum = 0;
    for (double v : ms) sum += v;
    std::sort(ms.begin(), ms.end());
    std::printf("%-12s pictures=%5zu mean=%9.5f p50=%9.5f p95=%9.5f p99=%9.5f max=%9.4f ms\n", name, ms.size(), sum / double(ms.size()),
                ms[ms.size() / 2], ms[ms.size() * 95 / 100], ms[ms.size() * 99 / 100], ms.back());
}
}

int main(int argc, char** argv) {
    if (argc < 6) {
        std::cerr << "usage: ib_us_perf_route ENTRY_DIR ROUTE DATA_DIR FLASH FIELDS [--software] [--sync] [--stretch N] [--scale 1-4] [--window] [--mods DIR]\n";
        return 2;
    }
    bool software = false, sync = false, window = false;
    unsigned scale = 1;
    const char* mods = nullptr; // folder of the texture packs, as the game opens it (it may be empty)
    size_t stretch = 500;
    for (int i = 6; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--software")) software = true;
        else if (!std::strcmp(argv[i], "--sync")) sync = true;
        else if (!std::strcmp(argv[i], "--window")) window = true;
        else if (!std::strcmp(argv[i], "--mods") && i + 1 < argc) mods = argv[++i];
        else if (!std::strcmp(argv[i], "--scale") && i + 1 < argc) scale = unsigned(std::clamp(std::atoi(argv[++i]), 1, 4));
        else if (!std::strcmp(argv[i], "--stretch") && i + 1 < argc) stretch = size_t(std::max(1, std::atoi(argv[++i])));
        else { std::cerr << "unknown option " << argv[i] << '\n'; return 2; }
    }
    try {
        std::vector<std::pair<uint32_t, uint32_t>> buttons, sticks;
        std::ifstream in(argv[2]);
        for (std::string word; in >> word;) {
            uint32_t a = 0, b = 0;
            if (word == "press" && in >> a >> std::hex >> b >> std::dec) buttons.emplace_back(a, b);
            else if (word == "stick" && in >> a >> std::hex >> b >> std::dec) sticks.emplace_back(a, b);
            else if (in >> a) {} // capture, every, max
            else throw std::runtime_error("invalid route entry: " + word);
        }
        if (buttons.empty()) throw std::runtime_error("empty route");
        const fs::path data = argv[3];
        ib::port::FileTreeDisc disc(data / "files", ib::port::loadIndex(data / "disc.index"));
        ib::boot::HybridMachine::Inputs inputs;
        inputs.entry = argv[1];
        inputs.flash = argv[4];
        inputs.disc = &disc;
#ifdef IB_HAS_VULKAN
        ib::native::render::VulkanBackend vulkan; // outlives the machine
#endif
        ib::native::render::TexturePacks packs; // so do the packs
        if (mods) packs = ib::native::render::TexturePacks::discover(mods);
        ib::native::render::TextureReplacer textures(packs);
        ib::boot::HybridMachine m(inputs);
        if (mods) m.bus.renderTextures = &textures;
        std::string backend = "software";
#ifdef IB_HAS_VULKAN
        if (!software && vulkan.available()) { m.bus.renderBackend = &vulkan; backend = "vulkan (" + vulkan.device() + ")"; }
#else
        (void)software;
#endif
        m.bus.asyncRender = !sync;
        m.bus.renderScale = scale;
        uint32_t polls = 0;
        ib::port::FunctionPad pad([&] {
            ++polls;
            uint32_t pressed = 0, stick = 0x8080;
            for (auto& [poll, mask] : buttons) if (poll <= polls) pressed = mask;
            for (auto& [poll, xy] : sticks) if (poll <= polls) stick = xy;
            ib::port::PadState s;
            s.buttons = uint16_t(pressed);
            s.stickX = uint8_t(stick);
            s.stickY = uint8_t(stick >> 8);
            return s;
        });
        m.bus.pad = &pad;
        LastFrame frames;
        frames.keep = window;
#ifdef IB_PERF_WINDOW
        std::unique_ptr<Window> shown;
        if (window) {
            shown = std::make_unique<Window>();
            if (!shown->presenter.available()) throw std::runtime_error("--window needs Vulkan");
        }
#else
        if (window) throw std::runtime_error("--window needs Windows and Vulkan");
#endif
        m.attachFrames(frames);
        HashAudio audio;
        m.aica.audio = &audio;

        const uint64_t limit = std::strtoull(argv[5], nullptr, 10);
        std::vector<double> all, part, replacing, replacingPart;
        double soundBefore = 0, waitBefore = 0, renderBefore = 0, showSeconds = 0;
        double textureSeen = 0;
        uint64_t blocksBefore = 0, rendersBefore = 0, rendersSeen = 0;
        std::printf("backend=%s async=%d scale=%u window=%d\n", backend.c_str(), int(!sync), scale, int(window));
#ifdef IB_PERF_SAMPLER
        ib::perf::Sampler sampler;
#endif
        while (m.bus.fields < limit) {
            const uint64_t target = m.bus.fields + 1;
            const auto start = std::chrono::steady_clock::now();
            try { while (m.bus.fields < target) m.step(); }
            catch (const std::exception& e) { throw std::runtime_error(m.describe(e)); }
#ifdef IB_PERF_WINDOW
            if (shown) {
                const auto before = std::chrono::steady_clock::now();
                shown->show(frames);
                showSeconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - before).count();
            }
#endif
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            all.push_back(ms);
            part.push_back(ms);
            if (m.bus.renders != rendersSeen) { // the host time of the pictures finished in this field
                const double t = (m.bus.textureSeconds - textureSeen) * 1000;
                replacing.push_back(t);
                replacingPart.push_back(t);
                rendersSeen = m.bus.renders;
                textureSeen = m.bus.textureSeconds;
            }
            if (part.size() == stretch || m.bus.fields == limit) {
                char name[32];
                std::snprintf(name, sizeof name, "to %llu", static_cast<unsigned long long>(m.bus.fields));
                const double n = double(part.size());
                report(name, part);
                std::printf("             per field: sound=%.2f ms, waiting for a render=%.2f ms, render thread=%.2f ms, blocks=%.0f, renders=%.2f\n",
                            (m.bus.soundSeconds - soundBefore) * 1000 / n, (m.bus.renderWaitSeconds - waitBefore) * 1000 / n,
                            (m.bus.renderSeconds - renderBefore) * 1000 / n, double(m.blocks - blocksBefore) / n,
                            double(m.bus.renders - rendersBefore) / n);
                soundBefore = m.bus.soundSeconds;
                waitBefore = m.bus.renderWaitSeconds;
                renderBefore = m.bus.renderSeconds;
                blocksBefore = m.blocks;
                rendersBefore = m.bus.renders;
                if (mods) reportTextures("  textures", replacingPart);
                part.clear();
                replacingPart.clear();
            }
        }
#ifdef IB_PERF_SAMPLER
        sampler.report();
#endif
        m.bus.finishRender();
        report("all", all);
        if (mods) {
            reportTextures("all textures", replacing);
            const auto s = textures.stats();
            std::printf("packs: indexed=%llu identified=%llu loaded=%llu rejected=%llu dropped=%llu MiB=%.0f most_MiB=%.0f\n",
                        (unsigned long long)packs.stats().indexed, (unsigned long long)s.identified, (unsigned long long)s.loaded,
                        (unsigned long long)s.rejected, (unsigned long long)s.dropped, double(s.bytes) / 1048576,
                        double(s.mostBytes) / 1048576);
        }
        std::printf("pictures: shown=%llu large=%llu showing=%.2f ms per field\n", static_cast<unsigned long long>(frames.visible),
                    static_cast<unsigned long long>(frames.large), showSeconds * 1000 / double(std::max<size_t>(1, all.size())));
        Hash state;
        state.add(m.bus.ram.data(), m.bus.ram.size());
        state.add(m.bus.soundRam.data(), m.bus.soundRam.size());
        state.add(m.state.r, sizeof m.state.r);
        state.add(m.state.fr, sizeof m.state.fr);
        state.add(m.state.xf, sizeof m.state.xf);
        state.add(&m.state.pc, sizeof m.state.pc);
        Hash video;
        video.add(m.bus.vram.data(), m.bus.vram.size());
        std::printf("state=%016llx vram=%016llx audio=%016llx audio_frames=%llu polls=%u renders=%llu\n",
                    static_cast<unsigned long long>(state.value), static_cast<unsigned long long>(video.value),
                    static_cast<unsigned long long>(audio.hash.value), static_cast<unsigned long long>(audio.frames), polls,
                    static_cast<unsigned long long>(m.bus.renders));
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
