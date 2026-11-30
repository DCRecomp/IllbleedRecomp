// SPDX-License-Identifier: MIT
#pragma once
// Movies (IB12): Sofdec SFD files (MPEG program stream with MPEG-1 video and
// CRI ADX audio), decoded natively. Playback follows the audio clock: the
// frame shown is the newest one due at the audio position (videoFrameAt).
#include "ib/video_timeline.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace ib::native {

struct AdxAudio {
    uint32_t sampleRate = 0;
    unsigned channels = 0;
    std::vector<int16_t> samples; // interleaved
    uint64_t frames() const { return channels ? samples.size() / channels : 0; }
};
// Decodes a standard ADX stream (type 3, 4-bit, 18-byte blocks, version 3 or 4).
AdxAudio decodeAdx(std::span<const uint8_t> stream);

struct MovieFrame {
    MediaTime time{};
    int width = 0, height = 0;
    std::vector<uint32_t> rgba; // RGBA8888 bytes in memory order R, G, B, A
};

class SofdecMovie {
public:
    explicit SofdecMovie(const std::filesystem::path& file);
    SofdecMovie(std::vector<uint8_t> videoStream, AdxAudio audio);
    ~SofdecMovie();
    SofdecMovie(const SofdecMovie&) = delete;
    SofdecMovie& operator=(const SofdecMovie&) = delete;

    const AdxAudio& audio() const { return audio_; }
    double frameRate() const { return frameRate_; }
    int width() const { return width_; }
    int height() const { return height_; }
    // Decodes the next video frame in order; false at the end of the stream.
    bool nextFrame(MovieFrame& frame);
    void rewind();

private:
    struct Decoder;
    std::vector<uint8_t> video_;
    AdxAudio audio_;
    std::unique_ptr<Decoder> decoder_;
    double frameRate_ = 0;
    int width_ = 0, height_ = 0;
    void open();
};

// Playback state driven by the audio output clock (frames of audio played).
class MoviePlayer {
public:
    MoviePlayer(std::span<const MediaTime> frameTimes, uint64_t audioFrames, uint32_t sampleRate);
    // Index of the video frame to show; nullopt before the first one or after an interruption.
    std::optional<size_t> frameAt(uint64_t audioFramesPlayed) const;
    // Ends when the audio is consumed and the last frame has been due, or on interruption.
    bool finished(uint64_t audioFramesPlayed) const;
    void interrupt() { interrupted_ = true; }
    bool interrupted() const { return interrupted_; }

private:
    std::vector<MediaTime> times_;
    uint64_t audioFrames_;
    uint32_t rate_;
    bool interrupted_ = false;
};

struct Rect { int x = 0, y = 0, width = 0, height = 0; };
// Largest rectangle with the display aspect (4:3 for the Dreamcast output)
// centred in the window: black bars on the sides or at the top and bottom.
Rect fitAspect(int windowWidth, int windowHeight, double aspect = 4.0 / 3.0);

} // namespace ib::native
