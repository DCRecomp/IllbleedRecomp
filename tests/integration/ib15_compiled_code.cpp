// SPDX-License-Identifier: MIT
// IB15 gate: the code compiled at installation behaves exactly like the
// interpreters it replaces. First the sound driver (ib-recomp --arm7)
// behaves exactly like the reference ARM7 interpreter. The IB06 route runs
// from the entry capture three times with the same SH-4 code: with the
// interpreter, with the compiled driver, and with a compiled driver whose
// executed ADD-immediate instructions were altered (negative). The first two
// must agree bit for bit (every audio sample, voice events, ARM state and
// sound RAM); the third must differ. Then the whole product configuration
// from the disc (IP.BIN bootstrap, copied routines and driver compiled)
// against everything interpreted: RAM, VRAM and audio must be identical. The
// two parts (driver, disc) are separate tests, so they can run side by side.
#include "compiled_inputs.hpp"
#include "ib/port/providers.hpp"

#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {
struct Route {
    std::vector<std::pair<uint32_t, uint32_t>> buttons, stick;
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
        else if ((word == "capture" || word == "every" || word == "max") && in >> a) {}
        else throw std::runtime_error("invalid route entry: " + word);
    }
    return r;
}

uint64_t fnv(uint64_t h, const void* data, size_t n) {
    const auto* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}

class HashSink final : public ib::port::AudioSink {
public:
    void play(const ib::port::AudioBlock& b) override {
        hash = fnv(hash, b.stereo.data(), b.stereo.size_bytes());
        frames += b.stereo.size() / 2;
    }
    uint64_t hash = 0xcbf29ce484222325ull, frames = 0;
};

struct Result {
    uint64_t ram = 0, vram = 0, fieldsRun = 0, sh4Interpreted = 0;
    size_t copiesInRam = 0;
    uint64_t audio = 0, frames = 0, events = 0, eventHash = 0, armInstructions = 0, armInterpreted = 0, soundRam = 0,
             armState = 0, audible = 0;
    bool operator==(const Result& o) const {
        return audio == o.audio && frames == o.frames && events == o.events && eventHash == o.eventHash &&
               armInstructions == o.armInstructions && soundRam == o.soundRam && armState == o.armState;
    }
};

std::set<uint32_t> mutatedWords;
bool mutatedDriver(ib::aica::Arm7& c, uint32_t addr, unsigned& cycles) {
    if (mutatedWords.count(addr)) {
        cycles = c.execute(addr, c.fetch(addr) ^ 1u); // immediate changed by one
        return true;
    }
    return ib::sound::runDriver(c, addr, cycles);
}

Result run(const fs::path& entry, const Route& route, const char* gdi, const char* flash, uint64_t fields,
           ib::aica::Arm7::Compiled driver, ib::aica::Arm7::Coverage* coverage, bool compiledSh4 = true) {
    ib::boot::HybridMachine::Inputs in{entry, gdi, flash};
    static const ib::port::FixedClock clock(1'600'000'000); // the same console clock in every run
    in.clock = &clock;
    if (compiledSh4) {
        in.codeCopies = ib::boot::usCodeCopies();
        in.bootstrap = {&ib::bootimage::runBlock, ib::bootimage::words, ib::bootimage::wordCount};
    }
    in.soundDriver = driver;
    ib::boot::HybridMachine m(in);
    m.aica.cpu().coverage = coverage;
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
    HashSink sink;
    m.aica.audio = &sink;
    Result r;
    r.eventHash = 0xcbf29ce484222325ull;
    m.aica.onVoice = [&](const ib::aica::Aica::VoiceEvent& e) {
        ++r.events;
        const uint64_t v[3] = {e.sample, e.channel, uint64_t(e.kind)};
        r.eventHash = fnv(r.eventHash, v, sizeof v);
    };
    while (m.bus.fields < fields) {
        try { m.step(); } catch (const std::exception& e) { throw std::runtime_error(m.describe(e)); }
    }
    m.aica.flushAudio();
    r.audio = sink.hash;
    r.frames = sink.frames;
    r.audible = m.aica.output.audibleFrames;
    r.armInstructions = m.aica.cpu().instructions;
    r.armInterpreted = m.aica.cpu().interpreted;
    r.soundRam = fnv(0xcbf29ce484222325ull, m.bus.soundRam.data(), m.bus.soundRam.size());
    uint32_t regs[17];
    for (unsigned i = 0; i < 16; ++i) regs[i] = m.aica.cpu().r(i);
    regs[16] = m.aica.cpu().cpsr();
    r.armState = fnv(0xcbf29ce484222325ull, regs, sizeof regs);
    r.ram = fnv(0xcbf29ce484222325ull, m.bus.ram.data(), m.bus.ram.size());
    if (const char* dump = std::getenv("IB15_DUMP_DIR")) { // diagnostics: the RAM of each run
        static int n = 0;
        std::ofstream(fs::path(dump) / ("ram" + std::to_string(n++) + ".bin"), std::ios::binary)
            .write(reinterpret_cast<const char*>(m.bus.ram.data()), std::streamsize(m.bus.ram.size()));
    }
    m.bus.finishRender();
    r.vram = fnv(0xcbf29ce484222325ull, m.bus.vram.data(), m.bus.vram.size());
    r.fieldsRun = m.bus.fields;
    r.sh4Interpreted = m.interpreted;
    for (const auto& copy : ib::boot::usCodeCopies()) r.copiesInRam += m.copyIntact(copy);
    return r;
}

void print(const char* name, const Result& r) {
    std::printf("%s: audio=%016llx frames=%llu audible=%llu events=%llu event_hash=%016llx arm=%llu arm_interpreted=%llu "
                "sound_ram=%016llx arm_state=%016llx\n",
                name, (unsigned long long)r.audio, (unsigned long long)r.frames, (unsigned long long)r.audible,
                (unsigned long long)r.events, (unsigned long long)r.eventHash, (unsigned long long)r.armInstructions,
                (unsigned long long)r.armInterpreted, (unsigned long long)r.soundRam, (unsigned long long)r.armState);
}
int discPart(const Route& route, const char* gdi, const char* flash, uint64_t fields) {
    // The whole product configuration from the disc (IP.BIN bootstrap, copied routines and
    // driver compiled) against everything interpreted: the same machine after the route.
    const Result discInterp = run({}, route, gdi, flash, fields, nullptr, nullptr, false);
    const Result discCompiled = run({}, route, gdi, flash, fields, &ib::sound::runDriver, nullptr, true);
    const bool discSame = discInterp == discCompiled && discInterp.ram == discCompiled.ram &&
                          discInterp.vram == discCompiled.vram && discCompiled.sh4Interpreted == 0 &&
                          discCompiled.armInterpreted == 0 && discInterp.sh4Interpreted > 0 &&
                          discCompiled.copiesInRam == ib::boot::usCodeCopies().size();
    std::printf("disc interpreted: ram=%016llx vram=%016llx audio=%016llx sh4_interpreted=%llu\n",
                (unsigned long long)discInterp.ram, (unsigned long long)discInterp.vram,
                (unsigned long long)discInterp.audio, (unsigned long long)discInterp.sh4Interpreted);
    std::printf("disc compiled:    ram=%016llx vram=%016llx audio=%016llx sh4_interpreted=%llu\n",
                (unsigned long long)discCompiled.ram, (unsigned long long)discCompiled.vram,
                (unsigned long long)discCompiled.audio, (unsigned long long)discCompiled.sh4Interpreted);
    std::printf("copies_in_ram=%zu\ndisc_same=%d\n", discCompiled.copiesInRam, int(discSame));
    std::printf(discSame ? "disc compiled ok\n" : "disc compiled FAILED\n");
    return discSame ? 0 : 1;
}
}

int main(int argc, char** argv) {
    const std::string part = argc == 7 ? argv[6] : "";
    if (part != "driver" && part != "disc") {
        std::cerr << "usage: ib15_compiled_code ENTRY_CAPTURE ROUTE GDI FLASH FIELDS driver|disc\n";
        return 2;
    }
    try {
        const Route route = readRoute(argv[2]);
        const uint64_t fields = std::stoull(argv[5]);
        if (part == "disc") return discPart(route, argv[3], argv[4], fields);
        ib::aica::Arm7::Coverage coverage;
        const Result interp = run(argv[1], route, argv[3], argv[4], fields, nullptr, &coverage);
        const Result compiled = run(argv[1], route, argv[3], argv[4], fields, &ib::sound::runDriver, nullptr);
        // Negative: every executed ADD with an immediate operand gets another immediate.
        for (uint32_t i = 0; i < coverage.seen.size(); ++i)
            if (coverage.seen[i] && (coverage.first[i] & 0x0fe00000u) == 0x02800000u) mutatedWords.insert(i * 4);
        const Result mutated = run(argv[1], route, argv[3], argv[4], fields, &mutatedDriver, nullptr);
        print("interpreter", interp);
        print("compiled", compiled);
        print("mutated", mutated);
        std::printf("mutated_words=%zu\n", mutatedWords.size());
        const bool same = interp == compiled;
        const bool silent = interp.audible == 0;
        const bool clean = compiled.armInterpreted == 0 && interp.armInterpreted == interp.armInstructions;
        const bool caught = !(mutated == interp) && !mutatedWords.empty();
        std::printf("same=%d audible=%d compiled_only=%d negative_caught=%d\n", int(same), int(!silent), int(clean), int(caught));
        if (same && !silent && clean && caught) {
            std::printf("sound driver compiled ok\n");
            return 0;
        }
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "ib15_compiled_code failed: " << e.what() << '\n';
        return 1;
    }
}
