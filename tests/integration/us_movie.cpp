// SPDX-License-Identifier: MIT
// IB12 validation host: decodes the Sofdec movie of the user's disc and
// checks it against an independent decoder (ffmpeg output: RGBA frames and
// 16-bit PCM), then checks audio/video synchronisation on the audio clock,
// the end of playback, an interruption and the aspect-ratio rectangle.
#include "ib/movie.hpp"

#include <cmath>
#include <fstream>
#include <iostream>
#include <vector>

using namespace ib::native;
namespace fs = std::filesystem;

namespace {
std::vector<uint8_t> readAll(const fs::path& p) {
    std::ifstream in(p, std::ios::binary | std::ios::ate);
    if (!in) throw std::runtime_error("cannot open " + p.string());
    std::vector<uint8_t> d(size_t(in.tellg()));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(d.data()), std::streamsize(d.size()));
    return d;
}
int failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "ok   " : "FAIL ") << what << '\n';
    failures += !ok;
}
}

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "usage: ib_us_movie SFD REFERENCE_RGBA REFERENCE_PCM\n";
        return 2;
    }
    try {
        SofdecMovie movie(argv[1]);
        const auto& audio = movie.audio();
        std::cout << "video " << movie.width() << "x" << movie.height() << " @ " << movie.frameRate() << " fps, audio "
                  << audio.sampleRate << " Hz x" << audio.channels << ", " << audio.frames() << " frames\n";

        // Video against the independent decoder.
        const auto ref = readAll(argv[2]);
        const size_t frameBytes = size_t(movie.width()) * movie.height() * 4;
        std::vector<MediaTime> times;
        MovieFrame f;
        double worst = 1e9, sum = 0;
        while (movie.nextFrame(f)) {
            const size_t i = times.size();
            times.push_back(f.time);
            if ((i + 1) * frameBytes > ref.size()) continue;
            const uint8_t* a = reinterpret_cast<const uint8_t*>(f.rgba.data());
            const uint8_t* b = ref.data() + i * frameBytes;
            double se = 0;
            for (size_t k = 0; k < frameBytes; ++k) if (k % 4 != 3) { const double d = double(a[k]) - b[k]; se += d * d; }
            const double mse = se / (frameBytes / 4 * 3);
            const double psnr = mse == 0 ? 99 : 10 * std::log10(255.0 * 255.0 / mse);
            worst = std::min(worst, psnr);
            sum += psnr;
        }
        const size_t refFrames = ref.size() / frameBytes;
        check(times.size() == refFrames, "frame count " + std::to_string(times.size()) + " = reference " + std::to_string(refFrames));
        check(!times.empty() && worst >= 30.0, "every frame within 30 dB of the reference (worst " + std::to_string(worst) +
                                                   " dB, mean " + std::to_string(times.empty() ? 0 : sum / times.size()) + " dB)");
        bool regular = true;
        for (size_t i = 1; i < times.size(); ++i)
            regular &= std::abs((times[i] - times[i - 1]).count() - 1e6 / movie.frameRate()) < 1000;
        check(regular, "frame times advance one frame period each");

        // Audio against the independent decoder: identical samples.
        const auto pcm = readAll(argv[3]);
        const auto* r = reinterpret_cast<const int16_t*>(pcm.data());
        const size_t n = std::min(audio.samples.size(), pcm.size() / 2);
        size_t differing = 0;
        for (size_t i = 0; i < n; ++i) differing += audio.samples[i] != r[i];
        check(n == audio.samples.size() && differing == 0, "ADX samples identical to the reference (" + std::to_string(differing) +
                                                              " differing of " + std::to_string(n) + ")");

        // Synchronisation: the streams end within one video frame of each other.
        const double videoSeconds = times.size() / movie.frameRate(), audioSeconds = double(audio.frames()) / audio.sampleRate;
        check(std::abs(videoSeconds - audioSeconds) <= 1.0 / movie.frameRate(),
              "video " + std::to_string(videoSeconds) + " s and audio " + std::to_string(audioSeconds) + " s end together");

        // Playback on the audio clock, polled every 1/60 s of audio.
        MoviePlayer player(times, audio.frames(), audio.sampleRate);
        const uint64_t step = audio.sampleRate / 60;
        std::vector<bool> shown(times.size(), false);
        size_t last = 0;
        bool monotonic = true, onTime = true;
        uint64_t played = 0;
        for (; !player.finished(played); played += step) {
            const auto idx = player.frameAt(played);
            if (!idx) continue;
            monotonic &= *idx >= last;
            last = *idx;
            shown[*idx] = true;
            const int64_t position = int64_t(played * 1000000 / audio.sampleRate);
            onTime &= times[*idx].count() <= position && (*idx + 1 == times.size() || times[*idx + 1].count() > position);
            if (played > audio.frames() * 2) break;
        }
        size_t skipped = 0;
        for (bool s : shown) skipped += !s;
        check(monotonic && onTime, "the frame shown is the newest one due at the audio position");
        check(skipped == 0, "every frame shown at 60 Hz (" + std::to_string(skipped) + " skipped)");
        check(player.finished(played) && played >= audio.frames() && played < audio.frames() + step,
              "playback ends when the audio ends");

        // Interruption (Start pressed) at 3 s.
        MoviePlayer skip(times, audio.frames(), audio.sampleRate);
        const uint64_t at = 3 * uint64_t(audio.sampleRate);
        const bool before = skip.frameAt(at).has_value() && !skip.finished(at);
        skip.interrupt();
        check(before && skip.finished(at) && !skip.frameAt(at + step), "interruption ends playback and shows no further frame");

        // Display aspect 4:3 in different windows.
        const auto full = fitAspect(640, 480), wide = fitAspect(1280, 720), tall = fitAspect(800, 800);
        check(full.width == 640 && full.height == 480 && full.x == 0 && full.y == 0, "4:3 window filled");
        check(wide.width == 960 && wide.height == 720 && wide.x == 160 && wide.y == 0, "16:9 window: bars on the sides");
        check(tall.width == 800 && tall.height == 600 && tall.x == 0 && tall.y == 100, "square window: bars at top and bottom");
        return failures ? 1 : 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
