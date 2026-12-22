// SPDX-License-Identifier: MIT
#pragma once
// SDL3 audio output (IB14): plays the 44.1 kHz stereo frames of the game on
// the default playback device. The game runs on the video clock, so the
// queue is kept between a small cushion and a latency ceiling: blocks that
// would exceed the ceiling are dropped, and an empty queue is refilled with
// the cushion of silence.
#include "ib/port/port.hpp"

#include <cstdint>

struct SDL_AudioStream;

namespace ib::native {

class SdlAudio final : public port::AudioSink {
public:
    static constexpr int kRate = 44100;
    explicit SdlAudio(unsigned cushionMs = 40, unsigned ceilingMs = 160);
    ~SdlAudio() override;
    SdlAudio(const SdlAudio&) = delete;
    SdlAudio& operator=(const SdlAudio&) = delete;

    bool available() const { return stream_ != nullptr; }
    void play(const port::AudioBlock& block) override;
    void setMuted(bool muted) { muted_ = muted; }
    // Output level, 0..1 (the player volume).
    void setGain(float gain);
    // Sound waiting to be played, in milliseconds.
    double queuedMs() const;

    uint64_t framesQueued = 0, framesDropped = 0, underruns = 0;

private:
    SDL_AudioStream* stream_ = nullptr;
    int cushionBytes_ = 0, ceilingBytes_ = 0;
    bool started_ = false, muted_ = false;
};

} // namespace ib::native
