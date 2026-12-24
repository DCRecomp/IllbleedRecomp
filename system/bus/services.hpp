// SPDX-License-Identifier: MIT
#pragma once
// IB15: the native service operations the game's device accesses are compiled to (the native
// sites tables in config/, used by ib-recomp --sites). Each id names a service; the address
// the game passes must belong to it. The numbers are part of the tables: never renumber.
#include <cstdint>

namespace ib::boot {

enum class Service : uint32_t {
    Timer = 1,          // SH-4 timer unit (TMU)
    Clock = 2,          // real-time clock of the sound area
    SoundControl = 3,   // sound CPU control (0x00702c00)
    SystemInfo = 4,     // revision, modem identification, expansion probes
    Cable = 5,          // video cable detection (port data register)
    Serial = 6,         // serial port setup
    Interrupts = 7,     // Holly interrupt status and masks
    BusFifo = 8,        // G2 FIFO status
    ListDma = 9,        // channel-2 DMA (SB and SH-4 DMAC registers)
    G1 = 10,            // GD-ROM bus timings
    G2 = 11,            // G2 bus, its DMA and the generic G2 accessors (sound area, clock, expansion)
    Maple = 12,         // peripheral bus
    VideoInterface = 13,// PVR interface (texture DMA area)
    Video = 14,         // video state (PVR registers, palette, fog table)
    TextureMemory = 15, // texture and frame memory
    InterruptLevels = 16, // SH-4 interrupt priority registers
    SystemBus = 17,     // other system bus registers (memory modes, protections)
    SystemInit = 18,    // register tables written in a loop (any system bus, Holly or video register)
    SoundMemory = 19,   // sound RAM and sound registers through the G2 area
    Cache = 20,         // SH-4 cache and store queue control (CCR, QACR, MMU registers)
};

// Whether `physical` (area 0-7 address without the top bits, or a P4 address) belongs to `id`.
bool serviceOwns(uint32_t id, uint32_t address);
const char* serviceName(uint32_t id);

} // namespace ib::boot
