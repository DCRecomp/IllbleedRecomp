// SPDX-License-Identifier: MIT
#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <optional>
#include <span>

namespace ib::native {

using MediaTime = std::chrono::microseconds;

// Presentation timestamps must be in nondecreasing order and share the
// audio clock's origin. Return the newest frame due on that clock.
// At equal timestamps, the last frame in presentation order wins.
inline std::optional<std::size_t> videoFrameAt(std::span<const MediaTime> timestamps,
                                               MediaTime audioPosition) {
    const auto next = std::upper_bound(timestamps.begin(), timestamps.end(), audioPosition);
    if (next == timestamps.begin()) return std::nullopt;
    return static_cast<std::size_t>(next - timestamps.begin() - 1);
}

}
