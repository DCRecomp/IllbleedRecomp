// SPDX-License-Identifier: MIT
#include "ib/audio_mix.hpp"

#include <array>
#include <iostream>
#include <limits>

int main() {
    using namespace ib::native;
    using Sample = std::int16_t;
    constexpr std::array<Sample, 2> transient{28000, -28000};
    constexpr std::array<Sample, 2> repeated{25500, -25500};
    const std::array voices{AudioVoice{transient, 3, 255, false},
                            AudioVoice{repeated, 1, 64, true}};
    std::array<Sample, 7> output{}, split{};
    constexpr std::array<Sample, 7> expected{0, 6400, -6400, 32767, -32768, 6400, -6400};
    mixAudio(output, 0, voices);
    mixAudio(std::span(split).first(3), 0, voices);
    mixAudio(std::span(split).subspan(3), 3, voices);
    if (output != expected || split != expected) {
        std::cerr << "PCM mix or block timing mismatch\n";
        return 1;
    }
    mixAudio(output, std::numeric_limits<std::uint64_t>::max(), voices);
    if (output != std::array<Sample, 7>{6400, 0, 0, 0, 0, 0, 0}) {
        std::cerr << "sample position wrapped at the timeline limit\n";
        return 1;
    }
}
