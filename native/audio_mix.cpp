// SPDX-License-Identifier: MIT
#include "ib/audio_mix.hpp"

#include <algorithm>
#include <limits>

namespace ib::native {

void mixAudio(std::span<std::int16_t> output, std::uint64_t firstSample,
              std::span<const AudioVoice> voices) {
    std::uint64_t position = firstSample;
    for (auto current = output.begin(); current != output.end(); ++current) {
        std::int64_t mixed = 0;
        for (const auto& voice : voices) {
            if (position < voice.startSample || voice.samples.empty()) continue;
            auto offset = position - voice.startSample;
            if (voice.loop) offset %= voice.samples.size();
            if (offset < voice.samples.size()) {
                mixed += static_cast<std::int64_t>(voice.samples[offset]) * voice.volume / 255;
            }
        }
        *current = static_cast<std::int16_t>(std::clamp<std::int64_t>(
            mixed, std::numeric_limits<std::int16_t>::min(), std::numeric_limits<std::int16_t>::max()));
        if (position == std::numeric_limits<std::uint64_t>::max()) {
            std::fill(current + 1, output.end(), 0);
            break;
        }
        ++position;
    }
}

}
