// SPDX-License-Identifier: MIT
// IB14: the SDL3 playback sink. Plays 0.5 s of a quiet 440 Hz tone in 512-frame
// blocks at the game's pace and checks the queue policy (cushion, ceiling).
#include "ib/sdl_audio.hpp"

#include <chrono>
#include <cmath>
#include <iostream>
#include <thread>
#include <vector>

int main() {
    ib::native::SdlAudio out;
    if (!out.available()) {
        std::cout << "no playback device: skipped\n";
        return 0;
    }
    std::vector<int16_t> block(1024);
    uint64_t frame = 0;
    const auto start = std::chrono::steady_clock::now();
    for (int b = 0; b < 43; ++b) {
        for (size_t i = 0; i < 512; ++i, ++frame) {
            const auto v = int16_t(1500 * std::sin(2 * 3.14159265358979 * 440.0 * double(frame) / 44100.0));
            block[2 * i] = block[2 * i + 1] = v;
        }
        out.play({frame - 512, block});
        std::this_thread::sleep_until(start + std::chrono::microseconds(int64_t(frame) * 1000000 / 44100));
    }
    // A burst far above real time must be dropped at the latency ceiling.
    for (int b = 0; b < 40; ++b) out.play({frame, block});
    std::cout << "queued=" << out.framesQueued << " dropped=" << out.framesDropped << " underruns=" << out.underruns << '\n';
    const bool ok = out.framesQueued >= 43 * 512 && out.framesDropped > 0;
    std::cout << (ok ? "audio output ok\n" : "audio output FAILED\n");
    return ok ? 0 : 1;
}
