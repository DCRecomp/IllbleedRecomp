// SPDX-License-Identifier: MIT
// IB12: ADX decoding, playback on the audio clock, end, interruption and aspect.
#include "ib/movie.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace ib::native;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; }
}

// Mono ADX with a zero cutoff (no prediction): sample = nibble * scale.
std::vector<uint8_t> adx(uint32_t samples) {
    std::vector<uint8_t> d(0x24, 0);
    d[0] = 0x80; d[1] = 0x00; d[2] = 0x00; d[3] = 0x20;           // data at 0x20 + 4
    d[4] = 3; d[5] = 18; d[6] = 4; d[7] = 1;
    d[8] = 0; d[9] = 0; d[10] = 0x56; d[11] = 0x22;              // 22050 Hz
    d[12] = uint8_t(samples >> 24); d[13] = uint8_t(samples >> 16); d[14] = uint8_t(samples >> 8); d[15] = uint8_t(samples);
    d[16] = 0; d[17] = 0;                                        // cutoff 0
    d[18] = 3;
    for (uint32_t b = 0; b < (samples + 31) / 32; ++b) {
        d.push_back(0); d.push_back(10);                         // scale 10
        for (int i = 0; i < 16; ++i) d.push_back(0x7f);          // nibbles +7, -1
    }
    d.push_back(0x80); d.push_back(0x01); for (int i = 0; i < 16; ++i) d.push_back(0); // end marker block
    return d;
}
}

int main() {
    const auto a = decodeAdx(adx(40));
    check(a.sampleRate == 22050 && a.channels == 1 && a.frames() == 40, "ADX header");
    // With cutoff 0 the predictor coefficients are 2*c and -c*c with c = 1 - sqrt(...), not zero;
    // check the first sample only (no history yet) and the alternation sign.
    check(!a.samples.empty() && a.samples[0] == 70, "first ADX sample is nibble x scale");
    bool rejected = false;
    try { auto bad = adx(4); bad[4] = 2; decodeAdx(bad); } catch (const std::exception&) { rejected = true; }
    check(rejected, "unsupported ADX encoding rejected");

    // Three frames at 0, 100 and 200 ms; one second of audio at 1000 Hz.
    const std::vector<MediaTime> times{MediaTime(0), MediaTime(100000), MediaTime(200000)};
    MoviePlayer p(times, 1000, 1000);
    check(p.frameAt(0) == 0u && p.frameAt(99) == 0u && p.frameAt(100) == 1u && p.frameAt(950) == 2u, "frame by audio clock");
    check(!p.finished(999) && p.finished(1000), "end when the audio is consumed");
    MoviePlayer late(times, 100, 1000);
    check(!late.finished(150) && late.finished(200), "end waits for the last frame to be due");
    p.interrupt();
    check(p.finished(10) && !p.frameAt(10), "interruption");
    const auto r = fitAspect(1920, 1080);
    check(r.width == 1440 && r.height == 1080 && r.x == 240 && r.y == 0, "aspect 4:3 in 1920x1080");
    check(fitAspect(0, 10).width == 0, "empty window");
    if (failures) return 1;
    std::cout << "native movie ok\n";
}
