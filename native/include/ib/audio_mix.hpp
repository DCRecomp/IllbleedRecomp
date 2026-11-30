// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <span>

namespace ib::native {

struct AudioVoice {
    std::span<const std::int16_t> samples;
    std::uint64_t startSample;
    std::uint8_t volume; // 255 is unity gain.
    bool loop;
};

// Mixes PCM mono voices at a common sample rate. A non-looping voice ends
// after its last sample. Accumulation is clipped once, after summing all voices.
void mixAudio(std::span<std::int16_t> output, std::uint64_t firstSample,
              std::span<const AudioVoice> voices);

}
