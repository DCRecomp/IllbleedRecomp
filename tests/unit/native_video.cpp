// SPDX-License-Identifier: MIT
#include "ib/video_timeline.hpp"

#include <array>
#include <iostream>

int main() {
    using namespace std::chrono_literals;
    using ib::native::MediaTime;
    using ib::native::videoFrameAt;
    constexpr std::array<MediaTime, 4> timestamps{10ms, 40ms, 40ms, 120ms};

    if (videoFrameAt({}, 1s) || videoFrameAt(timestamps, 9ms) ||
        videoFrameAt(timestamps, 10ms) != 0 || videoFrameAt(timestamps, 39ms) != 0 ||
        videoFrameAt(timestamps, 40ms) != 2 || videoFrameAt(timestamps, 119ms) != 2 ||
        videoFrameAt(timestamps, 1s) != 3) {
        std::cerr << "video frame selection differs from the audio clock\n";
        return 1;
    }
}
