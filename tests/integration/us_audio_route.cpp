// SPDX-License-Identifier: MIT
// IB14 game-level audio check: plays the IB06 route with the AICA voices
// feeding an audio sink and reports the voice events, the output levels and
// the sample clock against the SH-4 clock and the video fields. Writes the
// output as a WAV file for listening.
#include "ib/port/providers.hpp"
#include "compiled_inputs.hpp"
#ifdef IB_HAS_VULKAN
#include "ib/vulkan_backend.hpp"
#endif

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cmath>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {
struct WavSink final : ib::port::AudioSink {
    std::vector<int16_t> stereo;
    uint64_t next = 0;
    bool contiguous = true;
    void play(const ib::port::AudioBlock& b) override {
        contiguous = contiguous && b.firstSample == next;
        next = b.firstSample + b.stereo.size() / 2;
        stereo.insert(stereo.end(), b.stereo.begin(), b.stereo.end());
    }
    void write(const fs::path& path) const {
        std::ofstream f(path, std::ios::binary);
        auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
        auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
        const uint32_t bytes = uint32_t(stereo.size() * 2);
        f.write("RIFF", 4); u32(36 + bytes); f.write("WAVEfmt ", 8);
        u32(16); u16(1); u16(2); u32(44100); u32(44100 * 4); u16(4); u16(16);
        f.write("data", 4); u32(bytes);
        f.write(reinterpret_cast<const char*>(stereo.data()), std::streamsize(bytes));
    }
};
}

int main(int argc, char** argv) {
    if (argc != 6) {
        std::cerr << "usage: ib_us_audio_route ENTRY ROUTE GDI FLASH OUTPUT_DIR\n";
        return 2;
    }
    try {
        std::vector<std::pair<uint32_t, uint32_t>> buttons, stick;
        uint32_t end = 0;
        {
            std::ifstream in(argv[2]);
            std::string w;
            uint32_t a, b;
            while (in >> w) {
                if (w == "press" && in >> a >> std::hex >> b >> std::dec) buttons.emplace_back(a, b);
                else if (w == "stick" && in >> a >> std::hex >> b >> std::dec) stick.emplace_back(a, b);
                else if (w == "capture" && in >> a) end = std::max(end, a);
                else if ((w == "every" || w == "max") && in >> a) {}
            }
        }
        const fs::path output = argv[5];
        fs::create_directories(output);
#ifdef IB_HAS_VULKAN
        ib::native::render::VulkanBackend vulkan; // outlives the machine
#endif
        ib::boot::HybridMachine m(withCompiledCode({argv[1], argv[3], argv[4]}));
#ifdef IB_HAS_VULKAN
        if (const char* b = std::getenv("IB_RENDER_BACKEND"); b && std::string(b) == "vulkan" && vulkan.available())
            m.bus.renderBackend = &vulkan;
#endif
        uint32_t polls = 0;
        ib::port::FunctionPad pad([&] {
            ++polls;
            uint32_t pressed = 0, xy = 0x8080;
            for (auto& [p, v] : buttons) if (p <= polls) pressed = v;
            for (auto& [p, v] : stick) if (p <= polls) xy = v;
            ib::port::PadState s;
            s.buttons = uint16_t(pressed);
            s.stickX = uint8_t(xy);
            s.stickY = uint8_t(xy >> 8);
            return s;
        });
        m.bus.pad = &pad;
        m.bus.asyncRender = std::getenv("IB_ASYNC_RENDER") != nullptr;
        // The game's display readout of every field, as Illbleed.exe does it.
        uint64_t shownFields = 0;
        m.bus.onDisplay = [&](bool odd, const ib::pvr::RegisterRead& regs) {
            std::vector<uint32_t> pixels;
            int w = 0, h = 0;
            ib::pvr::readFramebuffer(regs, m.bus.vram, odd, pixels, w, h);
            ++shownFields;
        };
        WavSink sink;
        m.aica.audio = &sink;
        uint64_t firstKeyOn = 0, firstKeyOnField = 0;
        std::vector<unsigned> channels(64);
        uint64_t pitchLfo = 0, ampLfo = 0, filtered = 0, effectOnly = 0, formats[4] = {};
        std::ofstream keys(output / "keys.tsv");
        m.aica.onVoice = [&](const ib::aica::Aica::VoiceEvent& e) {
            if (e.kind != ib::aica::Voice::Event::KeyOn) return;
            keys << e.sample << '\t' << m.bus.fields << '\t' << unsigned(e.channel) << '\n';
            if (!firstKeyOn) { firstKeyOn = e.sample; firstKeyOnField = m.bus.fields; }
            // Features outside the voice model, as programmed at key-on.
            const uint32_t base = uint32_t(e.channel) * 0x80;
            const uint32_t lfo = m.aica.readRegister(base + 0x1c, 2), level = m.aica.readRegister(base + 0x28, 2);
            const uint32_t format = (m.aica.readRegister(base, 2) >> 7) & 3;
            pitchLfo += ((lfo >> 5) & 7) != 0;
            ampLfo += (lfo & 7) != 0;
            filtered += !(level & 0x20);
            effectOnly += ((m.aica.readRegister(base + 0x24, 2) >> 8) & 15) == 0;
            ++formats[format];
            ++channels[e.channel];
        };
        const uint64_t startCycles = m.bus.cycles(), startSamples = m.aica.samples, startFields = m.bus.fields;
        // Host time per field (wall clock between two field starts).
        std::vector<double> fieldMs;
        auto lastField = std::chrono::steady_clock::now();
        uint64_t seenFields = m.bus.fields;
        while (polls < end) {
            if (m.bus.fields > 8000) throw std::runtime_error("field budget exceeded");
            m.step();
            if (m.bus.fields != seenFields) {
                seenFields = m.bus.fields;
                const auto now = std::chrono::steady_clock::now();
                fieldMs.push_back(std::chrono::duration<double, std::milli>(now - lastField).count());
                lastField = now;
            }
        }
        {
            auto sorted = fieldMs;
            std::sort(sorted.begin(), sorted.end());
            double total = 0;
            for (double v : fieldMs) total += v;
            auto at = [&](double q) { return sorted.empty() ? 0 : sorted[size_t(q * double(sorted.size() - 1))]; };
            size_t over = 0;
            for (double v : fieldMs) over += v > 16.68;
            std::cout << "field_ms mean=" << total / double(std::max<size_t>(fieldMs.size(), 1)) << " p50=" << at(0.5)
                      << " p95=" << at(0.95) << " p99=" << at(0.99) << " max=" << at(1.0)
                      << " over_16.7ms=" << over << "/" << fieldMs.size() << '\n'
                      << "host_seconds total=" << total / 1000 << " render=" << m.bus.renderSeconds
                      << " sound=" << m.bus.soundSeconds << " render_wait=" << m.bus.renderWaitSeconds
                      << " joins(next,field,vram)=" << m.bus.renderJoins[1] << ',' << m.bus.renderJoins[2] << ','
                      << m.bus.renderJoins[3] << '\n';
        }
        m.aica.flushAudio();
        sink.write(output / "route.wav");
        const auto& o = m.aica.output;
        const uint64_t cycles = m.bus.cycles() - startCycles, samples = m.aica.samples - startSamples;
        const uint64_t fields = m.bus.fields - startFields;
        // The SPG field rate: 59.94 Hz.
        const double perField = double(samples) / double(fields), expectedPerField = 44100.0 / 59.94;
        const double clockError = std::abs(double(samples) - double(cycles) / 4535.0);
        unsigned used = 0;
        for (unsigned c : channels) used += c != 0;
        const double rms = o.frames ? std::sqrt(o.sumSquares / (2.0 * double(o.frames))) : 0;
        const double rmsDb = rms > 0 ? 20 * std::log10(rms / 32768.0) : -999;
        // Loudness per second, to show where the game plays sound.
        std::cout << "seconds_rms_dbfs=";
        for (size_t s = 0; s + 88200 <= sink.stereo.size(); s += 88200) {
            double sq = 0;
            for (size_t i = s; i < s + 88200; ++i) sq += double(sink.stereo[i]) * sink.stereo[i];
            const double r = std::sqrt(sq / 88200.0);
            std::cout << (r > 0 ? int(std::lround(20 * std::log10(r / 32768.0))) : -99) << ' ';
        }
        std::cout << '\n'
                  << "fields=" << fields << " samples=" << samples << " samples_per_field=" << perField
                  << " expected=" << expectedPerField << " clock_error_samples=" << clockError << '\n'
                  << "key_ons=" << o.keyOns << " key_offs=" << o.keyOffs << " loops=" << o.loops << " ends=" << o.ends
                  << " channels_used=" << used << " max_voices=" << o.maxVoices << '\n'
                  << "key_on_formats pcm16=" << formats[0] << " pcm8=" << formats[1] << " adpcm=" << formats[2]
                  << " adpcm_stream=" << formats[3] << " pitch_lfo=" << pitchLfo << " amp_lfo=" << ampLfo
                  << " filter_on=" << filtered << " effect_send_only=" << effectOnly << '\n'
                  << "first_key_on_sample=" << firstKeyOn << " field=" << firstKeyOnField << '\n'
                  << "audible_share=" << double(o.audibleFrames) / double(std::max<uint64_t>(o.frames, 1))
                  << " rms_dbfs=" << rmsDb << " peak=" << o.peak << " clipped=" << o.clipped
                  << " contiguous=" << sink.contiguous << '\n';
        const bool synced = clockError <= 1.0 && std::abs(perField - expectedPerField) / expectedPerField < 0.01;
        // IB15: in the product configuration nothing runs on an interpreter.
        const bool compiledOnly = !compiledRequested() || (m.interpreted == 0 && m.aica.cpu().interpreted == 0);
        std::cout << "interpreted_instructions=" << m.interpreted << " arm_interpreted=" << m.aica.cpu().interpreted
                  << " compiled=" << compiledRequested() << '\n';
        const bool ok = compiledOnly && synced && sink.contiguous && o.keyOns > 0 && o.audibleFrames > o.frames / 10 &&
                        o.clipped < o.frames / 200;
        std::cout << (ok ? "audio route ok\n" : "audio route FAILED\n");
        return ok ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
