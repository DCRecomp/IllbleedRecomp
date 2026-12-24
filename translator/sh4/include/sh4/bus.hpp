// Source: Head Hunter Recompiled, translator/sh4/include/sh4/bus.hpp (MIT; see LICENSE.reference).
// SPDX-License-Identifier: MIT
// Interface de memoria guest - HH03.
// O executor do nucleo SH-4 acessa memoria exclusivamente por esta
// interface; a implementacao concreta pertence ao host (HH05+, HLE de
// boot) ou aos testes (RAM plana). O SH-4 gera excecao em acessos nao
// alinhados: aqui o concreto decide (hook documentado; o modelo HH03 nao
// implementa o clock do barramento).
#pragma once

#include <bit>
#include <cstdint>
#include <cstring>

namespace hh::sh4 {

class Sh4Bus {
public:
    virtual ~Sh4Bus() = default;

    virtual uint8_t read8(uint32_t addr) = 0;
    virtual uint16_t read16(uint32_t addr) = 0;
    virtual uint32_t read32(uint32_t addr) = 0;
    virtual void write8(uint32_t addr, uint8_t value) = 0;
    virtual void write16(uint32_t addr, uint16_t value) = 0;
    virtual void write32(uint32_t addr, uint32_t value) = 0;

    // IB15: a device access of the game compiled as a named native service operation (`id`
    // from the native sites table). The address is passed for the service to check.
    virtual uint32_t serviceRead(uint32_t id, unsigned width, uint32_t addr) {
        (void)id;
        return width == 1 ? read8(addr) : width == 2 ? read16(addr) : read32(addr);
    }
    virtual void serviceWrite(uint32_t id, unsigned width, uint32_t addr, uint32_t value) {
        (void)id;
        if (width == 1) write8(addr, uint8_t(value));
        else if (width == 2) write16(addr, uint16_t(value));
        else write32(addr, value);
    }

    // Same accesses as above for the generated code: aligned main RAM (area 3 of
    // every segment below P4) goes straight to the window set by the bus, and
    // everything else, including misaligned addresses, takes the virtual call.
    uint8_t load8(uint32_t a) { return direct(a, 0) ? window_[a & windowMask_] : read8(a); }
    uint16_t load16(uint32_t a) {
        if (!direct(a, 1)) return read16(a);
        uint16_t v;
        std::memcpy(&v, window_ + (a & windowMask_), 2);
        return v;
    }
    uint32_t load32(uint32_t a) {
        if (!direct(a, 3)) return read32(a);
        uint32_t v;
        std::memcpy(&v, window_ + (a & windowMask_), 4);
        return v;
    }
    void store8(uint32_t a, uint8_t v) {
        if (direct(a, 0)) window_[a & windowMask_] = v;
        else write8(a, v);
    }
    void store16(uint32_t a, uint16_t v) {
        if (direct(a, 1)) std::memcpy(window_ + (a & windowMask_), &v, 2);
        else write16(a, v);
    }
    void store32(uint32_t a, uint32_t v) {
        if (direct(a, 3)) std::memcpy(window_ + (a & windowMask_), &v, 4);
        else write32(a, v);
    }

protected:
    // `size` is a power of two; the memory must not move while the bus is in use.
    void setRamWindow(uint8_t* memory, uint32_t size) {
        if constexpr (std::endian::native != std::endian::little) return;
        window_ = memory;
        windowMask_ = size - 1;
        windowKey_ = 0x0c000000u;
    }

private:
    bool direct(uint32_t a, uint32_t align) const {
        return (a & (0x1c000000u | align)) == windowKey_ && a < 0xe0000000u;
    }
    uint8_t* window_ = nullptr;
    uint32_t windowMask_ = 0, windowKey_ = 0xffffffffu; // no window: never matches
};

} // namespace hh::sh4
