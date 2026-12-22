// SPDX-License-Identifier: MIT
#include "ib/sdl_audio.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <vector>

namespace ib::native {

SdlAudio::SdlAudio(unsigned cushionMs, unsigned ceilingMs) {
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return;
    const SDL_AudioSpec spec{SDL_AUDIO_S16LE, 2, kRate};
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!stream_) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return;
    }
    cushionBytes_ = int(kRate * cushionMs / 1000) * 4;
    ceilingBytes_ = int(kRate * ceilingMs / 1000) * 4;
}

SdlAudio::~SdlAudio() {
    if (!stream_) return;
    SDL_DestroyAudioStream(stream_);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void SdlAudio::setGain(float gain) {
    if (stream_) SDL_SetAudioStreamGain(stream_, gain < 0 ? 0.f : gain > 1 ? 1.f : gain);
}

double SdlAudio::queuedMs() const {
    return stream_ ? std::max(0, SDL_GetAudioStreamQueued(stream_)) * 1000.0 / (kRate * 4) : 0;
}

void SdlAudio::play(const port::AudioBlock& block) {
    if (!stream_ || block.stereo.empty()) return;
    const int bytes = int(block.stereo.size() * sizeof(int16_t));
    const int queued = SDL_GetAudioStreamQueued(stream_);
    if (queued == 0) {
        if (started_) ++underruns;
        const std::vector<uint8_t> silence(size_t(cushionBytes_), 0);
        SDL_PutAudioStreamData(stream_, silence.data(), cushionBytes_);
    } else if (queued + bytes > ceilingBytes_) {
        framesDropped += block.stereo.size() / 2;
        return;
    }
    if (muted_) {
        const std::vector<uint8_t> silence(size_t(bytes), 0);
        SDL_PutAudioStreamData(stream_, silence.data(), bytes);
    } else {
        SDL_PutAudioStreamData(stream_, block.stereo.data(), bytes);
    }
    framesQueued += block.stereo.size() / 2;
    if (!started_) {
        SDL_ResumeAudioStreamDevice(stream_);
        started_ = true;
    }
}

} // namespace ib::native
