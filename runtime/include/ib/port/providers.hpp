// SPDX-License-Identifier: MIT
#pragma once
// Generic providers and adapters over the port interfaces: metering wrappers,
// a shadow comparator for disc providers, clocks and a directory store.
#include "ib/port/port.hpp"

#include <filesystem>
#include <functional>
#include <memory>

namespace ib::port {

// Counts calls, sectors and host time spent in another disc provider.
class MeteredDisc final : public DiscSource {
public:
    explicit MeteredDisc(DiscSource& inner) : inner_(inner) {}
    std::vector<DiscTrack> tracks() const override { return inner_.tracks(); }
    SectorRead read(uint32_t fad, uint32_t count, std::span<uint8_t> out) override;
    std::string describe() const override { return "metered(" + inner_.describe() + ")"; }
    const BoundaryStats& stats() const { return stats_; }

private:
    DiscSource& inner_;
    BoundaryStats stats_;
};

// Answers from the primary provider and reads the same sectors from the
// secondary one; counts sectors whose bytes or status differ.
class ShadowDisc final : public DiscSource {
public:
    ShadowDisc(DiscSource& primary, DiscSource& secondary) : primary_(primary), secondary_(secondary) {}
    std::vector<DiscTrack> tracks() const override { return primary_.tracks(); }
    SectorRead read(uint32_t fad, uint32_t count, std::span<uint8_t> out) override;
    std::string describe() const override { return "shadow(" + primary_.describe() + ", " + secondary_.describe() + ")"; }
    const BoundaryStats& stats() const { return stats_; }
    // First differing sector, when any.
    std::optional<uint32_t> firstMismatch() const { return firstMismatch_; }

private:
    DiscSource &primary_, &secondary_;
    BoundaryStats stats_;
    std::optional<uint32_t> firstMismatch_;
    std::vector<uint8_t> scratch_;
};

// Counts polls and changes of state of another pad provider.
class MeteredPad final : public PadSource {
public:
    explicit MeteredPad(PadSource& inner) : inner_(inner) {}
    bool connected(unsigned port) const override { return inner_.connected(port); }
    PadState poll(unsigned port) override;
    const BoundaryStats& stats() const { return stats_; } // units = state changes

private:
    PadSource& inner_;
    BoundaryStats stats_;
    PadState last_{};
};

// Pad driven by a function (scripts, keyboard snapshots).
class FunctionPad final : public PadSource {
public:
    explicit FunctionPad(std::function<PadState()> poll, unsigned port = 0) : poll_(std::move(poll)), port_(port) {}
    bool connected(unsigned port) const override { return port == port_; }
    PadState poll(unsigned port) override { return port == port_ ? poll_() : PadState{}; }

private:
    std::function<PadState()> poll_;
    unsigned port_;
};

// Counts presented fields and visible ones, forwarding to an optional sink.
class MeteredFrames final : public FrameSink {
public:
    explicit MeteredFrames(FrameSink* inner = nullptr) : inner_(inner) {}
    void present(const FrameView& frame) override;
    const BoundaryStats& stats() const { return stats_; } // units = visible fields

private:
    FrameSink* inner_;
    BoundaryStats stats_;
};

class HostClock final : public Clock {
public:
    uint32_t secondsSince1950() const override;
};

class FixedClock final : public Clock {
public:
    explicit FixedClock(uint32_t seconds) : seconds_(seconds) {}
    uint32_t secondsSince1950() const override { return seconds_; }

private:
    uint32_t seconds_;
};

// Blobs as files in one directory; writes replace the file atomically.
class DirectoryStore final : public NvStore {
public:
    explicit DirectoryStore(std::filesystem::path dir) : dir_(std::move(dir)) {}
    std::optional<std::vector<uint8_t>> load(std::string_view name) override;
    bool store(std::string_view name, std::span<const uint8_t> data) override;

private:
    std::filesystem::path dir_;
};

} // namespace ib::port
