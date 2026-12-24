// SPDX-License-Identifier: MIT
// IB14 synthetic audio checks: voice start and end events, levels, mixing,
// loops, pitch, ADPCM decoding and the sample clock. No game data.
#include "system/aica/aica.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <vector>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; }
}

constexpr uint32_t kTick = 4535; // SH-4 cycles per 44.1 kHz sample

struct Capture final : ib::port::AudioSink {
    std::vector<int16_t> stereo;
    uint64_t expectedFirst = 0;
    bool contiguous = true;
    void play(const ib::port::AudioBlock& b) override {
        contiguous = contiguous && b.firstSample == expectedFirst;
        expectedFirst = b.firstSample + b.stereo.size() / 2;
        stereo.insert(stereo.end(), b.stereo.begin(), b.stereo.end());
    }
    int16_t left(size_t i) const { return stereo[2 * i]; }
    int16_t right(size_t i) const { return stereo[2 * i + 1]; }
};

struct Rig {
    std::vector<uint8_t> ram = std::vector<uint8_t>(2u << 20);
    ib::aica::Aica aica{ram};
    Capture out;
    std::vector<ib::aica::Aica::VoiceEvent> events;
    Rig() {
        aica.audio = &out;
        aica.onVoice = [this](const ib::aica::Aica::VoiceEvent& e) { events.push_back(e); };
        aica.writeRegister(0x2800, 2, 15); // MVOL full
    }
    void reg(unsigned ch, unsigned field, uint16_t v) { aica.writeRegister(ch * 0x80 + field * 4, 2, v); }
    struct Sound {
        uint32_t address = 0;
        unsigned format = 0;
        bool loop = false;
        uint16_t lsa = 0, lea = 0;
        unsigned tl = 0, disdl = 15, dipan = 0;
        unsigned ar = 31, d1r = 0, d2r = 0, rr = 31, dl = 0;
        int oct = 0;
        unsigned fns = 0;
        bool filter = false;
        unsigned q = 4;
        uint16_t flv[5] = {0x1fff, 0x1fff, 0x1fff, 0x1fff, 0x1fff};
        unsigned far = 0, fd1r = 0, fd2r = 0, frr = 0;
    };
    // Programs a channel; the key-on happens on the next keyOn().
    void program(unsigned ch, const Sound& s) {
        reg(ch, 1, uint16_t(s.address));
        reg(ch, 2, s.lsa);
        reg(ch, 3, s.lea);
        reg(ch, 4, uint16_t(s.ar | s.d1r << 6 | s.d2r << 11));
        reg(ch, 5, uint16_t(s.rr | s.dl << 5 | 15u << 10)); // KRS off
        reg(ch, 6, uint16_t(s.fns | (unsigned(s.oct) & 15) << 11));
        reg(ch, 9, uint16_t(s.dipan | s.disdl << 8));
        reg(ch, 10, uint16_t(s.tl << 8 | (s.filter ? 0 : 0x20) | s.q));
        for (unsigned i = 0; i < 5; ++i) reg(ch, 11 + i, s.flv[i]);
        reg(ch, 16, uint16_t(s.fd1r | s.far << 8));
        reg(ch, 17, uint16_t(s.frr | s.fd2r << 8));
        reg(ch, 0, uint16_t((s.address >> 16) | s.format << 7 | (s.loop ? 0x200 : 0)));
    }
    uint16_t word0(unsigned ch) { return uint16_t(aica.readRegister(ch * 0x80, 2)); }
    void keyOn(unsigned ch) { reg(ch, 0, uint16_t((word0(ch) & 0x3fff) | 0xc000)); }
    void keyOff(unsigned ch) { reg(ch, 0, uint16_t((word0(ch) & 0x3fff) | 0x8000)); }
    void run(uint64_t samples) { aica.run(samples * kTick); aica.flushAudio(); }
    void pcm16(uint32_t address, const std::vector<int16_t>& s) { std::memcpy(&ram[address], s.data(), s.size() * 2); }
    size_t count(ib::aica::Voice::Event kind) const {
        return size_t(std::count_if(events.begin(), events.end(), [&](auto& e) { return e.kind == kind; }));
    }
};

bool near(int a, int b, int tolerance) { return std::abs(a - b) <= tolerance; }

void testStartEndAndClock() {
    Rig r;
    r.pcm16(0x1000, std::vector<int16_t>(1000, 8000));
    r.program(0, {.address = 0x1000, .lea = 1000});
    r.run(10);
    r.keyOn(0);
    r.run(1100);
    check(r.aica.samples == 1110, "sample clock: one frame per 4535 SH-4 cycles");
    check(r.out.stereo.size() == 2 * 1110 && r.out.contiguous, "sink receives every frame, contiguous");
    check(r.events.size() == 2 && r.events[0].kind == ib::aica::Voice::Event::KeyOn && r.events[0].sample == 10,
          "key-on event at the write sample");
    check(r.events.size() == 2 && r.events[1].kind == ib::aica::Voice::Event::Ended &&
              r.events[1].sample == 10 + 999, "end event when the one-shot reaches LEA");
    check(r.out.left(9) == 0 && r.out.left(12) == 8000 && r.out.right(500) == 8000, "unity level while playing");
    check(r.out.left(10 + 1000) == 0 && r.out.right(1100) == 0, "silence after the end");
    check(!r.aica.voice(0).active(), "voice inactive after the end");
    // Channel monitor after the end: released, silent.
    r.aica.writeRegister(0x280c, 2, 0);
    check((r.aica.readRegister(0x2810, 2) & 0x7fff) == (3u << 13 | 0x1fff), "monitor reports release and silence");
}

void testLevels() {
    struct Case { unsigned tl, disdl, dipan, mvol; int left, right; const char* what; };
    const Case cases[] = {
        {16, 15, 0, 15, 4000, 4000, "TL 16 is -6 dB"},
        {0, 13, 0, 15, 4000, 4000, "DISDL 13 is -6 dB"},
        {0, 15, 0x04, 15, 2000, 8000, "pan 4 lowers the left 12 dB"},
        {0, 15, 0x14, 15, 8000, 2000, "pan 0x14 lowers the right 12 dB"},
        {0, 15, 0, 13, 4000, 4000, "MVOL 13 is -6 dB"},
        {0, 0, 0, 15, 0, 0, "DISDL 0 is silent"},
        {0, 15, 0x0f, 15, 0, 8000, "pan 15 mutes the left"},
    };
    for (const Case& c : cases) {
        Rig r;
        r.aica.writeRegister(0x2800, 2, c.mvol);
        r.pcm16(0, std::vector<int16_t>(400, 8000));
        r.program(0, {.lea = 400, .tl = c.tl, .disdl = c.disdl, .dipan = c.dipan});
        r.keyOn(0);
        r.run(100);
        check(near(r.out.left(50), c.left, 2) && near(r.out.right(50), c.right, 2), c.what);
    }
}

void testMixing() {
    Rig r;
    r.pcm16(0, std::vector<int16_t>(400, 8000));
    r.pcm16(0x2000, std::vector<int16_t>(400, -3000));
    r.pcm16(0x4000, std::vector<int16_t>(400, 30000));
    r.program(0, {.lea = 400});
    r.program(1, {.address = 0x2000, .lea = 400});
    r.keyOn(0);
    r.keyOn(1);
    r.run(50);
    check(r.out.left(20) == 5000 && r.out.right(20) == 5000, "two voices add");
    r.program(2, {.address = 0x4000, .lea = 400});
    r.keyOn(2);
    r.run(50);
    check(r.out.left(80) == 32767 && r.aica.output.clipped > 0, "the mix saturates once, after the sum");
    check(r.aica.output.maxVoices == 3, "voice count");
}

void testLoopsAndMonitor() {
    Rig r;
    std::vector<int16_t> ramp(300);
    for (size_t i = 0; i < ramp.size(); ++i) ramp[i] = int16_t(i * 10);
    r.pcm16(0, ramp);
    r.program(5, {.loop = true, .lsa = 100, .lea = 200});
    r.keyOn(5);
    r.run(1000);
    // Positions 0..199 once, then 100..199 repeatedly: loops at frames 199, 299, ...
    const size_t loops = r.count(ib::aica::Voice::Event::Looped);
    check(loops == 9, "one loop event per 100 samples");
    check(r.count(ib::aica::Voice::Event::Ended) == 0, "a looping voice keeps playing");
    check(r.out.left(150) == 1500 && r.out.left(250) == 1500 && r.out.left(950) == 1500, "loop replays LSA..LEA");
    r.aica.writeRegister(0x280c, 2, 5u << 8);
    const uint32_t monitor = r.aica.readRegister(0x2810, 2);
    check((monitor & 0x8000) && ((monitor >> 13) & 3) == 2 && (monitor & 0x1fff) == 0,
          "monitor: loop flag, decay 2, full level");
    check(!(r.aica.readRegister(0x2810, 2) & 0x8000), "monitor read clears the loop flag");
    const uint32_t ca = r.aica.readRegister(0x2814, 2);
    check(ca >= 100 && ca < 200, "monitor position inside the loop");
    r.keyOff(5);
    r.run(200);
    check(r.count(ib::aica::Voice::Event::KeyOff) == 1 && r.count(ib::aica::Voice::Event::Ended) == 1,
          "key-off releases and ends the voice");
    const auto off = std::find_if(r.events.begin(), r.events.end(), [](auto& e) { return e.kind == ib::aica::Voice::Event::KeyOff; });
    const auto end = std::find_if(r.events.begin(), r.events.end(), [](auto& e) { return e.kind == ib::aica::Voice::Event::Ended; });
    // RR 31 (rate 62) releases over 3.6 ms, 159 samples.
    check(end->sample - off->sample >= 150 && end->sample - off->sample <= 170, "release time of rate 62");
}

void testPitch() {
    struct Case { int oct; unsigned fns; uint64_t end; const char* what; };
    const Case cases[] = {
        {0, 0, 1000, "1:1 pitch plays 1000 samples in 1000 frames"},
        {1, 0, 500, "octave up plays twice as fast"},
        {-1, 0, 2000, "octave down plays half as fast"},
        {0, 512, 667, "FNS 512 plays 1.5x"},
    };
    for (const Case& c : cases) {
        Rig r;
        r.pcm16(0, std::vector<int16_t>(1000, 1000));
        r.program(0, {.lea = 1000, .oct = c.oct, .fns = c.fns});
        r.keyOn(0);
        r.run(2100);
        const auto e = std::find_if(r.events.begin(), r.events.end(), [](auto& x) { return x.kind == ib::aica::Voice::Event::Ended; });
        check(e != r.events.end() && near(int(e->sample), int(c.end), 2), c.what);
    }
}

// Reference Yamaha 4-bit ADPCM encoder for the test signal.
std::vector<uint8_t> encodeAdpcm(const std::vector<int16_t>& pcm, std::vector<int16_t>& decoded) {
    static const int steps[8] = {230, 230, 230, 230, 307, 409, 512, 614};
    std::vector<uint8_t> out((pcm.size() + 1) / 2);
    int predicted = 0, quant = 127;
    for (size_t i = 0; i < pcm.size(); ++i) {
        int best = 0, bestError = 1 << 30, bestValue = 0;
        for (int code = 0; code < 16; ++code) {
            const int delta = std::min((quant * (2 * (code & 7) + 1)) >> 3, 0x7fff);
            const int value = std::clamp(code & 8 ? predicted - delta : predicted + delta, -32768, 32767);
            if (std::abs(value - pcm[i]) < bestError) { bestError = std::abs(value - pcm[i]); best = code; bestValue = value; }
        }
        predicted = bestValue;
        quant = std::clamp((quant * steps[best & 7]) >> 8, 127, 24576);
        out[i / 2] |= uint8_t(i & 1 ? best << 4 : best);
        decoded.push_back(int16_t(predicted));
    }
    return out;
}

void testAdpcm() {
    std::vector<int16_t> sine(4000), expected;
    for (size_t i = 0; i < sine.size(); ++i) sine[i] = int16_t(12000 * std::sin(double(i) * 2 * 3.14159265 * 441 / 44100));
    const auto bytes = encodeAdpcm(sine, expected);
    Rig r;
    std::memcpy(&r.ram[0x8000], bytes.data(), bytes.size());
    r.program(3, {.address = 0x8000, .format = 2, .loop = true, .lsa = 1000, .lea = 2000});
    r.keyOn(3);
    r.run(4000);
    // Frames 1..1999 play positions 1..1999 at 1:1; afterwards LSA..LEA repeats.
    bool decodeOk = true, loopOk = true;
    for (size_t i = 2; i < 1999; ++i) decodeOk = decodeOk && r.out.left(i) == expected[i];
    for (size_t i = 2000; i < 3999; ++i) loopOk = loopOk && r.out.left(i) == expected[1000 + (i - 2000) % 1000];
    check(decodeOk, "ADPCM decodes like the reference encoder's decoder");
    check(loopOk, "ADPCM loop restarts the predictor from the loop start");
    double err = 0;
    for (size_t i = 2; i < 1999; ++i) err = std::max(err, std::abs(double(r.out.left(i)) - sine[i]));
    check(err < 1500, "ADPCM output follows the source signal");
}

void testEnvelope() {
    Rig r;
    r.pcm16(0, std::vector<int16_t>(60000, 16000));
    // Attack rate 20 (index 40: 12 ms), decay 1 to DL 8 (attenuation 0x100) at rate 20 (170 ms).
    r.program(0, {.lea = 60000, .ar = 20, .d1r = 20, .d2r = 0, .rr = 31, .dl = 8});
    r.keyOn(0);
    r.run(40000);
    int attackDone = -1;
    for (int i = 0; i < 5000 && attackDone < 0; ++i) if (r.out.left(size_t(i)) >= 15990) attackDone = i;
    check(attackDone > 300 && attackDone < 800, "attack reaches full level in about 12 ms");
    // 0x100 attenuation = 64 units = -24 dB: 16000 / 16 = 1000.
    check(near(r.out.left(39000), 1000, 20), "decay 1 settles at the decay level");
    check(r.aica.voice(0).phase() == ib::aica::EgPhase::Decay2, "decay 2 holds at rate 0");
}
double rmsOf(const Capture& c, size_t from, size_t to) {
    double sq = 0;
    for (size_t i = from; i < to; ++i) sq += double(c.left(i)) * c.left(i);
    return std::sqrt(sq / double(to - from));
}

void testFilter() {
    // A square wave at 11 kHz (period 4) and a constant level.
    std::vector<int16_t> square(4000), dc(4000, 6000);
    for (size_t i = 0; i < square.size(); ++i) square[i] = int16_t(i & 2 ? -8000 : 8000);
    const double open = [&] {
        Rig r;
        r.pcm16(0, square);
        r.program(0, {.lea = 4000, .filter = true});
        r.keyOn(0);
        r.run(3000);
        return rmsOf(r.out, 1000, 3000);
    }();
    check(open > 7000, "open filter (FLV 0x1fff, Q 4) passes the square wave");
    const uint16_t low = 0x1000; // exponent 8: cutoff far below 11 kHz
    Rig r;
    r.pcm16(0, square);
    r.pcm16(0x10000, dc);
    r.program(0, {.lea = 4000, .filter = true, .flv = {low, low, low, low, low}});
    r.program(1, {.address = 0x10000, .lea = 4000, .disdl = 0, .filter = true, .flv = {low, low, low, low, low}});
    r.keyOn(0);
    r.run(3000);
    check(rmsOf(r.out, 1000, 3000) < open / 20, "low cutoff removes the 11 kHz square wave");
    Rig d;
    d.pcm16(0, dc);
    d.program(0, {.lea = 4000, .filter = true, .flv = {low, low, low, low, low}});
    d.keyOn(0);
    d.run(3000);
    check(near(d.out.left(2500), 6000, 30), "the low-pass keeps unity gain at DC");
    // Filter envelope: the cutoff moves from FLV0 toward FLV1 at the attack rate, then to FLV2.
    Rig e;
    e.pcm16(0, std::vector<int16_t>(60000, 1000));
    e.program(0, {.lea = 60000, .filter = true, .flv = {0x0400, 0x1800, 0x1000, 0x1000, 0x0000}, .far = 31, .fd1r = 31, .frr = 31});
    e.keyOn(0);
    e.run(10);
    const uint32_t early = e.aica.voice(0).cutoff();
    e.run(20000);
    check(early > 0x0400 && early < 0x1800, "filter attack moves from FLV0 toward FLV1");
    check(e.aica.voice(0).cutoff() == 0x1000, "filter settles at FLV2 after decay 1");
    e.keyOff(0);
    e.run(30);
    check(e.aica.voice(0).cutoff() < 0x1000, "filter release moves toward FLV4");
}
} // namespace

int main() {
    testStartEndAndClock();
    testLevels();
    testMixing();
    testLoopsAndMonitor();
    testPitch();
    testAdpcm();
    testEnvelope();
    testFilter();
    if (failures) return 1;
    std::cout << "audio synthesis ok\n";
}
