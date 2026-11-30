// SPDX-License-Identifier: MIT
#pragma once

#include <algorithm>
#include <cstdint>

namespace ib::native {

// Normalize a signed 16-bit stick axis to [-1, 1]. Rescale the travel
// outside the dead zone so that both endpoints remain reachable.
constexpr float normalizeStickAxis(std::int16_t raw, std::uint16_t deadZone) {
    const int sample = raw;
    const int magnitude = sample < 0 ? -sample : sample;
    const int threshold = std::min<int>(deadZone, 32766);
    if (magnitude <= threshold) return 0.0f;

    const int maximum = sample < 0 ? 32768 : 32767;
    const auto travel = static_cast<float>(magnitude - threshold) /
                        static_cast<float>(maximum - threshold);
    return sample < 0 ? -travel : travel;
}

}
