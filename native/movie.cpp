// SPDX-License-Identifier: MIT
#include "ib/movie.hpp"

#define PL_MPEG_IMPLEMENTATION
#include "pl_mpeg.h"

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace ib::native {
namespace {
uint16_t be16(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }
uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
}

AdxAudio decodeAdx(std::span<const uint8_t> d) {
    if (d.size() < 20 || d[0] != 0x80 || d[1] != 0x00) throw std::runtime_error("not an ADX stream");
    const size_t start = size_t(be16(&d[2])) + 4;
    const unsigned type = d[4], block = d[5], bits = d[6], channels = d[7];
    if (type != 3 || block != 18 || bits != 4 || channels < 1 || channels > 2 || start > d.size())
        throw std::runtime_error("unsupported ADX encoding");
    AdxAudio out;
    out.channels = channels;
    out.sampleRate = be32(&d[8]);
    const uint32_t total = be32(&d[12]);
    const double cutoff = be16(&d[16]);
    if (!out.sampleRate) throw std::runtime_error("invalid ADX sample rate");
    // Prediction coefficients from the high-pass cutoff, 12 fractional bits.
    const double a = std::sqrt(2.0) - std::cos(2.0 * 3.14159265358979323846 * cutoff / out.sampleRate);
    const double b = std::sqrt(2.0) - 1.0;
    const double c = (a - std::sqrt((a + b) * (a - b))) / b;
    const int c0 = int(std::lrint(c * 2.0 * 4096)), c1 = int(std::lrint(-(c * c) * 4096));
    out.samples.assign(size_t(total) * channels, 0);
    int s1[2] = {0, 0}, s2[2] = {0, 0};
    const size_t blocks = (total + 31) / 32;
    for (size_t blk = 0; blk < blocks; ++blk) {
        for (unsigned ch = 0; ch < channels; ++ch) {
            const size_t at = start + (blk * channels + ch) * 18;
            if (at + 18 > d.size()) { out.samples.resize(std::min(out.samples.size(), blk * 32 * channels)); return out; }
            const int scale = be16(&d[at]);
            if (scale & 0x8000) { out.samples.resize(std::min(out.samples.size(), blk * 32 * channels)); return out; } // end marker
            for (int i = 0; i < 32; ++i) {
                const uint8_t byte = d[at + 2 + size_t(i / 2)];
                int nibble = i & 1 ? byte & 15 : byte >> 4;
                if (nibble & 8) nibble -= 16;
                const int s0 = std::clamp(nibble * scale + ((c0 * s1[ch] + c1 * s2[ch]) >> 12), -32768, 32767);
                s2[ch] = s1[ch];
                s1[ch] = s0;
                const size_t frame = blk * 32 + size_t(i);
                if (frame < total) out.samples[frame * channels + ch] = int16_t(s0);
            }
        }
    }
    return out;
}

struct SofdecMovie::Decoder {
    plm_video_t* video = nullptr;
    ~Decoder() { if (video) plm_video_destroy(video); }
};

SofdecMovie::SofdecMovie(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    if (!in) throw std::runtime_error("cannot open " + file.string());
    std::vector<uint8_t> data(size_t(in.tellg()));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(data.data()), std::streamsize(data.size()));
    // Program stream: MPEG-1 video in 0xE0, ADX audio in 0xC0.
    plm_buffer_t* buffer = plm_buffer_create_with_memory(data.data(), data.size(), 0);
    plm_demux_t* demux = plm_demux_create(buffer, 1);
    std::vector<uint8_t> adx;
    while (plm_packet_t* p = plm_demux_decode(demux)) {
        if (p->type == PLM_DEMUX_PACKET_VIDEO_1) video_.insert(video_.end(), p->data, p->data + p->length);
        else if (p->type == PLM_DEMUX_PACKET_AUDIO_1) adx.insert(adx.end(), p->data, p->data + p->length);
    }
    plm_demux_destroy(demux);
    if (video_.empty() || adx.empty()) throw std::runtime_error("SFD without video or audio stream");
    // The stream stops without a sequence end code; add one so the decoder
    // completes the last picture and releases the held reference frame.
    for (uint8_t b : {0x00, 0x00, 0x01, 0xb7}) video_.push_back(b);
    audio_ = decodeAdx(adx);
    open();
}

SofdecMovie::SofdecMovie(std::vector<uint8_t> videoStream, AdxAudio audio) : video_(std::move(videoStream)), audio_(std::move(audio)) {
    open();
}

SofdecMovie::~SofdecMovie() = default;

void SofdecMovie::open() {
    decoder_ = std::make_unique<Decoder>();
    // The decoder moves bytes inside its buffer as it discards them: give it a copy it frees.
    auto* copy = static_cast<uint8_t*>(PLM_MALLOC(video_.size()));
    std::copy(video_.begin(), video_.end(), copy);
    plm_buffer_t* buffer = plm_buffer_create_with_memory(copy, video_.size(), 1);
    // A fixed-memory buffer shrinks as read bytes are discarded, so pl_mpeg
    // never sees its end; all data is present, so a request for more means the end.
    plm_buffer_set_load_callback(buffer, [](plm_buffer_t* b, void*) { b->has_ended = TRUE; }, nullptr);
    decoder_->video = plm_video_create_with_buffer(buffer, 1);
    if (!plm_video_has_header(decoder_->video)) throw std::runtime_error("MPEG-1 video without a sequence header");
    width_ = plm_video_get_width(decoder_->video);
    height_ = plm_video_get_height(decoder_->video);
    frameRate_ = plm_video_get_framerate(decoder_->video);
}

bool SofdecMovie::nextFrame(MovieFrame& f) {
    plm_frame_t* frame = plm_video_decode(decoder_->video);
    plm_video_t* v = decoder_->video;
    if (!frame && v->has_reference_frame && plm_buffer_has_ended(v->buffer)) {
        // pl_mpeg releases the held reference frame at the end only when the
        // last decoded picture is I or P; a stream ending in a B picture still
        // owes that frame (display order ... B P).
        v->has_reference_frame = FALSE;
        frame = &v->frame_backward;
        frame->time = v->time;
    }
    if (!frame) return false;
    f.width = int(frame->width);
    f.height = int(frame->height);
    f.time = MediaTime(int64_t(std::llround(frame->time * 1e6)));
    f.rgba.assign(size_t(f.width) * f.height, 0xffffffffu);
    plm_frame_to_rgba(frame, reinterpret_cast<uint8_t*>(f.rgba.data()), f.width * 4);
    return true;
}

void SofdecMovie::rewind() { open(); }

MoviePlayer::MoviePlayer(std::span<const MediaTime> frameTimes, uint64_t audioFrames, uint32_t sampleRate)
    : times_(frameTimes.begin(), frameTimes.end()), audioFrames_(audioFrames), rate_(sampleRate) {}

std::optional<size_t> MoviePlayer::frameAt(uint64_t played) const {
    if (interrupted_ || !rate_) return std::nullopt;
    const MediaTime position(int64_t(played * 1000000 / rate_));
    return videoFrameAt(times_, position);
}

bool MoviePlayer::finished(uint64_t played) const {
    if (interrupted_) return true;
    if (played < audioFrames_) return false;
    const MediaTime position(int64_t(played * 1000000 / rate_));
    return times_.empty() || position >= times_.back();
}

Rect fitAspect(int w, int h, double aspect) {
    if (w <= 0 || h <= 0) return {};
    Rect r;
    if (double(w) / h > aspect) { r.height = h; r.width = int(std::lround(h * aspect)); }
    else { r.width = w; r.height = int(std::lround(w / aspect)); }
    r.x = (w - r.width) / 2;
    r.y = (h - r.height) / 2;
    return r;
}

} // namespace ib::native
