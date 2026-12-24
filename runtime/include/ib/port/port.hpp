// SPDX-License-Identifier: MIT
#pragma once
// Native port boundaries (IB07). Typed interfaces between the game and the
// host: no guest addresses, no SH-4 state, no Dreamcast register layouts.
// The hybrid boot reaches them through adapters (legacy/); native providers
// implement them directly. Each interface has a metering wrapper and, where
// two providers can answer the same request, a shadow comparator.
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ib::port {

// ---- Disc: 2048-byte user data sectors by frame address (FAD) ----
struct DiscTrack {
    uint32_t number = 0, fad = 0, length = 0;
    bool data = false;
};
enum class ReadStatus { Ok, OutOfRange, Failed };
struct SectorRead {
    ReadStatus status = ReadStatus::Ok;
    uint32_t sectors = 0; // sectors written to the output before any error
};
class DiscSource {
public:
    virtual ~DiscSource() = default;
    virtual std::vector<DiscTrack> tracks() const = 0;
    virtual SectorRead read(uint32_t fad, uint32_t count, std::span<uint8_t> out) = 0;
    virtual std::string describe() const = 0;
};

// ---- Controller: pressed buttons (Dreamcast bit order, 1 = pressed) ----
enum PadButton : uint16_t {
    PadC = 1u << 0, PadB = 1u << 1, PadA = 1u << 2, PadStart = 1u << 3,
    PadUp = 1u << 4, PadDown = 1u << 5, PadLeft = 1u << 6, PadRight = 1u << 7,
    PadZ = 1u << 8, PadY = 1u << 9, PadX = 1u << 10, PadD = 1u << 11,
};
struct PadState {
    uint16_t buttons = 0;
    uint8_t stickX = 0x80, stickY = 0x80; // 0x80 = centre
    uint8_t triggerL = 0, triggerR = 0;   // 0 = released
    bool operator==(const PadState&) const = default;
};
class PadSource {
public:
    virtual ~PadSource() = default;
    virtual bool connected(unsigned port) const = 0;
    virtual PadState poll(unsigned port) = 0;
};

// ---- Video: one displayed field as RGBA8888 rows ----
struct FrameView {
    uint64_t field = 0;
    int width = 0, height = 0;
    std::span<const uint32_t> rgba; // empty when the output is blanked
    // Nonzero: identifies the pixels; the same value again means the same picture
    // (a sink can skip copying it). Zero: unknown, always copy.
    uint64_t content = 0;
    bool wide = false; // a 16:9 picture; otherwise it is a 4:3 one, whatever its size
};
class FrameSink {
public:
    virtual ~FrameSink() = default;
    virtual void present(const FrameView& frame) = 0;
};

// ---- Audio: interleaved stereo signed 16-bit samples at 44.1 kHz ----
struct AudioBlock {
    uint64_t firstSample = 0;          // index of the first stereo frame since power-on
    std::span<const int16_t> stereo;   // left, right, left, right, ...
};
class AudioSink {
public:
    virtual ~AudioSink() = default;
    virtual void play(const AudioBlock& block) = 0;
};

// ---- Time: wall clock for the console real-time clock ----
class Clock {
public:
    virtual ~Clock() = default;
    virtual uint32_t secondsSince1950() const = 0;
};

// ---- Persistent storage: named binary blobs (flash, memory cards) ----
class NvStore {
public:
    virtual ~NvStore() = default;
    virtual std::optional<std::vector<uint8_t>> load(std::string_view name) = 0;
    virtual bool store(std::string_view name, std::span<const uint8_t> data) = 0;
};

// ---- Measurement ----
struct BoundaryStats {
    uint64_t calls = 0, units = 0, nanoseconds = 0, mismatches = 0, failures = 0;
};

} // namespace ib::port
