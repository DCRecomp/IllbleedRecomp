// SPDX-License-Identifier: MIT
#include "sh4/aot_standalone.hpp"

#include <array>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>

namespace hh::sh4::aot {
namespace {

constexpr auto exitAddress = std::numeric_limits<std::uint32_t>::max();

std::string hexAddress(std::uint32_t address) {
    std::ostringstream text;
    text << "0x" << std::hex << address;
    return text.str();
}

class StandaloneBus final : public Sh4Bus {
public:
    StandaloneBus(std::span<const std::uint16_t> image, std::uint32_t base)
        : image_(image), imageBytes_(static_cast<std::uint32_t>(image.size_bytes())), base_(base) {}

    std::uint32_t stackTop() const {
        return (base_ + imageBytes_ + standaloneScratchBytes) & ~3u;
    }

    std::uint8_t read8(std::uint32_t address) override {
        return static_cast<std::uint8_t>(read(address, 1));
    }

    std::uint16_t read16(std::uint32_t address) override {
        return static_cast<std::uint16_t>(read(address, 2));
    }

    std::uint32_t read32(std::uint32_t address) override { return read(address, 4); }
    void write8(std::uint32_t address, std::uint8_t value) override { write(address, 1, value); }
    void write16(std::uint32_t address, std::uint16_t value) override { write(address, 2, value); }
    void write32(std::uint32_t address, std::uint32_t value) override { write(address, 4, value); }

private:
    std::uint32_t offsetFor(std::uint32_t address, unsigned width) const {
        if (address & (width - 1)) {
            throw std::runtime_error("unaligned access at " + hexAddress(address));
        }
        if (address < base_ || address - base_ > imageBytes_ + standaloneScratchBytes - width) {
            throw std::runtime_error("unmapped access at " + hexAddress(address));
        }
        return address - base_;
    }

    std::uint32_t read(std::uint32_t address, unsigned width) const {
        const auto offset = offsetFor(address, width);
        std::uint32_t result = 0;
        for (unsigned byte = 0; byte < width; ++byte) {
            const auto index = offset + byte;
            const auto value = index < imageBytes_
                ? (image_[index / 2] >> (8 * (index % 2))) & 0xFFu
                : scratch_[index - imageBytes_];
            result |= value << (8 * byte);
        }
        return result;
    }

    void write(std::uint32_t address, unsigned width, std::uint32_t value) {
        const auto offset = offsetFor(address, width);
        if (offset < imageBytes_) {
            throw std::runtime_error("write to read-only image at " + hexAddress(address));
        }
        for (unsigned byte = 0; byte < width; ++byte) {
            scratch_[offset - imageBytes_ + byte] = static_cast<std::uint8_t>(value >> (8 * byte));
        }
    }

    std::span<const std::uint16_t> image_;
    std::uint32_t imageBytes_;
    std::uint32_t base_;
    std::array<std::uint8_t, standaloneScratchBytes> scratch_{};
};

} // namespace

void dispatch(Sh4State&, Sh4Bus&, std::uint32_t target) {
    throw std::runtime_error("no translated code at " + hexAddress(target));
}

void return_mismatch(Sh4State& state, Sh4Bus&, std::uint32_t expected) {
    throw std::runtime_error("returned to " + hexAddress(state.pc) + ", expected " + hexAddress(expected));
}

std::uint32_t executeStandalone(void (*program)(Sh4State&, Sh4Bus&), std::span<const std::uint16_t> image,
                  std::uint32_t base, std::uint32_t entry) {
    if (!standaloneImageFits(base, image.size())) {
        throw std::runtime_error("standalone memory range wraps");
    }
    StandaloneBus bus(image, base);
    Sh4State state;
    state.reset(entry);
    state.r[15] = bus.stackTop();
    state.pr = exitAddress;
    state.on_trapa = [](Sh4State&, std::uint32_t vector) {
        throw std::runtime_error("TRAPA " + hexAddress(vector) + " requires an exception handler");
    };
    state.on_ldtlb = [](Sh4State&) {
        throw std::runtime_error("LDTLB requires an MMU");
    };
    state.on_sleep = [](Sh4State&) {
        throw std::runtime_error("SLEEP requires interrupt handling");
    };
    program(state, bus);
    if (state.pc != exitAddress && state.pc != base + image.size_bytes()) {
        throw std::runtime_error("execution stopped at " + hexAddress(state.pc));
    }
    return state.r[0];
}

int runStandalone(void (*program)(Sh4State&, Sh4Bus&), std::span<const std::uint16_t> image,
                  std::uint32_t base, std::uint32_t entry) {
    try {
        const auto result = executeStandalone(program, image, base, entry);
        std::cout << "R0=" << result << '\n' << std::flush;
        if (!std::cout) throw std::runtime_error("cannot write R0 to stdout");
        return 0;
    } catch (const std::runtime_error& error) {
        std::cerr << "SH-4: " << error.what() << '\n';
        return 1;
    }
}

} // namespace hh::sh4::aot
