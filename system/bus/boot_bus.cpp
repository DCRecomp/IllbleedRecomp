// SPDX-License-Identifier: MIT
#include "boot_bus.hpp"
#include "services.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string_view>

namespace ib::boot {
namespace {
constexpr uint32_t sb = 0x005f6800, pvr = 0x005f8000, pvrEnd = 0x005fa000;
constexpr uint32_t irqStatus = 0x005f6900, irqMask2 = 0x005f6910;
constexpr uint32_t c2dStart = 0x005f6800, c2dLength = 0x005f6804, c2dTrigger = 0x005f6808;
constexpr uint32_t lmMode0 = 0x005f6884, lmMode1 = 0x005f6888;
constexpr uint32_t mapleStart = 0x005f6c04, mapleTrigger = 0x005f6c18, mapleEnable = 0x005f6c14;
constexpr uint32_t g2Base = 0x005f7800, g2End = 0x005f7880;
constexpr uint32_t startRenderReg = pvr + 0x14, taListInit = pvr + 0x144, taListCont = pvr + 0x160;
constexpr uint32_t taIspBase = pvr + 0x128, taItpCurrent = pvr + 0x138, taNextOpb = pvr + 0x134;
constexpr uint32_t taNextOpbInit = pvr + 0x164;
constexpr uint32_t spgInterrupt = pvr + 0xcc, spgControl = pvr + 0xd0;
constexpr uint32_t spgLoad = pvr + 0xd8, spgBlank = pvr + 0xdc, spgStatus = pvr + 0x10c;
constexpr uint64_t fieldCycles = 3333333; // NTSC 60 Hz, 200 MHz SH-4
constexpr uint64_t secondCycles = 200000000;
constexpr uint32_t sampleCycles = 4535; // 200 MHz / 44.1 kHz
constexpr uint32_t tmu = 0x1fd80000, intc = 0x1fd00000;
constexpr uint32_t bootRomEnd = 0x00200000;
constexpr uint32_t ramSize = 16u << 20, vramSize = 8u << 20;
constexpr uint32_t irqRenderDone = 0x7, irqMaple = 1u << 12, irqAicaDma = 1u << 15, irqCh2 = 1u << 19;
enum : uint32_t { evMapleDone = 1, evRenderDone = 2 };

[[noreturn]] void unsupported(uint32_t addr, unsigned width, bool writing) {
    char message[96];
    std::snprintf(message, sizeof message, "unsupported boot bus %s%u at 0x%08x",
                  writing ? "write" : "read", width * 8, addr);
    throw std::runtime_error(message);
}

uint32_t vramOffset(uint32_t p) {
    const uint32_t o = p & (vramSize - 1);
    if (p & 0x01000000) return o;
    return ((o & ~7u) >> 1) | (o & 3u) | ((o & 4u) << 20);
}

uint32_t load(const std::vector<uint8_t>& memory, size_t offset, unsigned width) {
    if constexpr (std::endian::native == std::endian::little) {
        const uint8_t* at = memory.data() + offset;
        if (width == 4) { uint32_t v; std::memcpy(&v, at, 4); return v; }
        if (width == 2) { uint16_t v; std::memcpy(&v, at, 2); return v; }
        return *at;
    }
    uint32_t value = 0;
    for (unsigned i = 0; i < width; ++i) value |= uint32_t(memory[offset+i]) << (8*i);
    return value;
}
void store(std::vector<uint8_t>& memory, size_t offset, unsigned width, uint32_t v) {
    if constexpr (std::endian::native == std::endian::little) {
        uint8_t* at = memory.data() + offset;
        if (width == 4) std::memcpy(at, &v, 4);
        else if (width == 2) std::memcpy(at, &v, 2);
        else *at = uint8_t(v);
        return;
    }
    for (unsigned i = 0; i < width; ++i) memory[offset+i] = uint8_t(v >> (8*i));
}

// Maple transfer time at 2 Mb/s from the console and 740 kb/s from devices.
uint64_t mapleCycles(uint32_t bytesIn, uint32_t bytesOut) {
    return uint64_t(bytesIn) * secondCycles / 250000 + uint64_t(bytesOut) * secondCycles / 92500;
}
}

BootBus::BootBus() : ram(ramSize), vram(vramSize), soundRam(2u << 20), vramDirty_(vramSize / vramPage, 1) {
    setRamWindow(ram.data(), ramSize); // never resized
    timers_[0].control = 2;
    // These two PVR values were read at the game entry in Flycast (USA, composite).
    holly(pvr + 0x44) = 0x0d;
    holly(pvr + 0x5c) = 0x2813be7f;
    // Holly reset values: soft reset, ISP feed, SDRAM refresh/arbitration/configuration, video start.
    holly(pvr + 0x08) = 0x7;
    holly(pvr + 0x98) = 0x00402000;
    holly(pvr + 0xa0) = 0x20;
    holly(pvr + 0xa4) = 0x1f;
    holly(pvr + 0xa8) = 0x15f28997;
    holly(pvr + 0xec) = 0x9d;
    holly(pvr + 0xf0) = 0x00150015;
    // RTC value read by the game in the reference run (seconds since 1950).
    rtc_ = 0x90aabf58;
}

uint32_t& BootBus::holly(uint32_t p) { return holly_[(p - sb) / 4]; }

void BootBus::restorePvrRegisters(const uint32_t* words, size_t count) {
    for (size_t i = 0; i < count && pvr + 4 * i < pvrEnd; ++i) {
        const uint32_t p = pvr + uint32_t(4 * i);
        if (p == pvr || p == pvr + 4 || p == spgStatus) continue; // identification and live status
        holly(p) = words[i];
    }
    calmUntil_ = 0;
}
uint32_t BootBus::lineCount() {
    const uint32_t lines = ((holly(spgLoad) >> 16) & 1023) + 1;
    return lines == 1 ? 525 : lines;
}

namespace {
bool traced(uint32_t a, bool all) {
    const uint32_t p = a & 0x1fffffffu;
    if (a >= 0xe0000000) return a >= 0xff000000;
    if (all) return p >> 26 != 3; // validation probe: everything but the main RAM
    return p >> 26 == 0 && !(p >= 0x00800000 && p < 0x01000000);
}
}
namespace {
// A device register: area 0 outside the sound RAM, and the SH-4 control registers (P4).
bool deviceRegister(uint32_t a) {
    if (a >= 0xff000000u) return true;
    if (a >= 0xe0000000u) return false;
    const uint32_t p = a & 0x1fffffffu;
    return p < 0x02000000u && !(p >= 0x00800000u && p < 0x01000000u);
}
}
// IB15.5: the game reaches the devices only through native service operations (serviceRead
// and serviceWrite, compiled at the sites of config/ib15_sites_*_us.tsv). A plain device access
// is code the sites tables do not cover: an error in the tests, served and counted in the game.
void BootBus::contract(uint32_t a, unsigned w, bool writing) {
    if (!guestAccess) return; // native code
    ++outsideContract;
    outside = {a, w, writing};
    if (!strictContract) return;
    char message[128];
    std::snprintf(message, sizeof message, "device %s%u at 0x%08x outside a native service site",
                  writing ? "write" : "read", w * 8, a);
    throw std::runtime_error(message);
}
uint8_t BootBus::read8(uint32_t a) { return uint8_t(traceRead(a, 1)); }
uint16_t BootBus::read16(uint32_t a) { return uint16_t(traceRead(a, 2)); }
uint32_t BootBus::read32(uint32_t a) { return traceRead(a, 4); }
void BootBus::write8(uint32_t a, uint8_t v) { traceWrite(a, 1, v); }
void BootBus::write16(uint32_t a, uint16_t v) { traceWrite(a, 2, v); }
void BootBus::write32(uint32_t a, uint32_t v) {
    if ((a & 0xfc000003u) == 0xe0000000u && !onAccess) { queues_[(a >> 2) & 15] = v; return; } // store queues
    traceWrite(a, 4, v);
}
// A site whose service does not own the address the game passes: the same rule.
void BootBus::serviceContract(uint32_t id, uint32_t a, unsigned w, bool writing) {
    if (!deviceRegister(a) || serviceOwns(id, a)) return; // memory passes
    ++outsideContract;
    outside = {a, w, writing};
    if (!strictContract) return;
    char message[160];
    std::snprintf(message, sizeof message, "native service %u (%s) cannot %s%u at 0x%08x", id, serviceName(id),
                  writing ? "write" : "read", w * 8, a);
    throw std::runtime_error(message);
}
uint32_t BootBus::serviceRead(uint32_t id, unsigned w, uint32_t a) {
    serviceContract(id, a, w, false);
    ++serviceCalls;
    ++serviceHits[id < serviceHits.size() ? id : 0];
    uint32_t v = read(a, w);
    if (w < 4) v &= (1u << (w * 8)) - 1;
    if (onAccess && traced(a, traceAll)) onAccess(1, w, a, v);
    return v;
}
void BootBus::serviceWrite(uint32_t id, unsigned w, uint32_t a, uint32_t v) {
    serviceContract(id, a, w, true);
    ++serviceCalls;
    ++serviceHits[id < serviceHits.size() ? id : 0];
    if (w < 4) v &= (1u << (w * 8)) - 1;
    if (onAccess && traced(a, traceAll)) onAccess(2, w, a, v);
    write(a, w, v);
}
uint32_t BootBus::traceRead(uint32_t a, unsigned w) {
    if (deviceRegister(a)) contract(a, w, false);
    const uint32_t v = read(a, w);
    if (onAccess && traced(a, traceAll)) onAccess(1, w, a, v);
    return v;
}
void BootBus::traceWrite(uint32_t a, unsigned w, uint32_t v) {
    if (deviceRegister(a)) contract(a, w, true);
    if (onAccess && traced(a, traceAll)) onAccess(2, w, a, v);
    write(a, w, v);
}

uint32_t BootBus::read(uint32_t a, unsigned w) {
    if (a % w) unsupported(a,w,false);
    const uint32_t p = a & 0x1fffffffu;
    const bool external = a < 0xe0000000;
    if (external && p >> 26 == 3) return load(ram, p & (ramSize - 1), w);
    if (external && p >= 0x00800000 && p < 0x01000000) return load(soundRam,p & 0x1fffff,w);
    if (external && p >= 0x00700000 && p < 0x00708000) {
        if (soundCpu) return soundCpu->readRegister(p & 0x7fff, w);
        if (p == 0x00702c00 && w == 4) return soundControl_;
        unsupported(a,w,false);
    }
    if (external && (p == 0x00710000 || p == 0x00710004) && w == 4) {
        const uint32_t now = rtc_ + uint32_t((cycles_ - rtcBase_) / secondCycles);
        return p == 0x00710000 ? now >> 16 : now & 0xffff;
    }
    // Modem identification bytes: USA country code, Rockwell 33.6K.
    if (external && (p == 0x00600000 || p == 0x00600004) && w == 1) return p & 4 ? 0x10 : 0x02;
    // Boot ROM: a null pointer of the game reads it on the console, and the game goes on. The product has no ROM.
    if (external && p < bootRomEnd) return 0;
    // Expansion area without a device answers zero.
    if (external && p >= 0x01000000 && p < 0x02000000) return 0;
    if (external && p >> 26 == 1) { joinVram(vramOffset(p)); return load(vram, vramOffset(p), w); }
    if (a >= 0x7c000000 && a < 0x80000000) {
        if (!(ccr_ & 0x20)) return 0;
        uint32_t v = 0;
        for (unsigned i = 0; i < w; ++i) v |= uint32_t(onChipRam_[onChipOffset(a) + i]) << (8 * i);
        return v;
    }
    if ((a & 0xfc000000) == 0xe0000000 && w == 4) return queues_[(a >> 2) & 15];
    if (a >= 0xf0000000 && a < 0xf8000000) return 0;
    if (p == 0x1f000010 && w == 4) return mmucr_;
    if (p == 0x1f00001c && w == 4) return ccr_;
    if (p == 0x1f000028 && w == 4) return intevt_;
    if ((p == 0x1f000038 || p == 0x1f00003c) && w == 4) return qacr_[(p >> 2) & 1];
    if (p >= 0x1f000000 && p < 0x1f000040 && w == 4 && p != 0x1f000010 && p != 0x1f00001c &&
        p != 0x1f000028 && p < 0x1f000038)
        return ccn_[(p & 0x3f) / 4];
    if (p == 0x1f80002c && w == 4) return pctra_;
    if (p == 0x1f800030 && w == 2) {
        uint32_t outputs = 0;
        for (unsigned i=0; i<16; ++i) outputs |= ((pctra_ >> (2*i)) & 1) << i;
        return (pdtra_ & outputs) | (0x0300 & ~outputs);
    }
    if (p >= intc && p <= intc + 12 && !(p & 3) && w == 2) return intc_[(p-intc)/4];
    if (p == 0x1fe80020 && w == 2) return scifFcr_;
    if (p >= 0x1fa00000 && p <= 0x1fa00040 && w == 4) return dmac_[(p-0x1fa00000)/4];
    if (p == tmu && w == 1) return timerOutput_;
    if (p == tmu + 4 && w == 1) return timerStart_;
    if (p >= tmu+8 && p <= tmu+40) {
        runTimers();
        const auto& channel = timers_[(p - tmu - 8)/12];
        switch ((p-tmu-8)%12) {
        case 0: if (w == 4) return channel.reload; break;
        case 4: if (w == 4) return channel.count; break;
        case 8: if (w == 2) return channel.control; break;
        }
    }
    if (external && p >= sb && p < pvrEnd && w == 4) {
        if (p == pvr) return 0x17fd11db;
        if (p == pvr + 4) return 0x11;
        if (p == sb + 0x9c) return 0xb;
        if (p == irqStatus) {
            uint32_t v = holly(irqStatus) & 0x3fffffff;
            if (holly(irqStatus + 4)) v |= 1u << 30;
            if (holly(irqStatus + 8)) v |= 1u << 31;
            return v;
        }
        if (p == spgStatus) {
            uint32_t line = uint32_t((cycles_ % fieldCycles) * lineCount() / fieldCycles);
            const uint32_t lo = holly(spgBlank) & 1023, hi = (holly(spgBlank) >> 16) & 1023;
            bool blank = lo <= hi ? (line >= lo && line < hi) : (line >= lo || line < hi);
            bool odd = (holly(spgControl) & 0x10) && ((cycles_ / fieldCycles) & 1);
            return line | (uint32_t(odd) << 10) | (uint32_t(blank) << 13);
        }
        return holly(p);
    }
    unsupported(a,w,false);
}

void BootBus::write(uint32_t a, unsigned w, uint32_t v) {
    if (a % w) unsupported(a,w,true);
    const uint32_t p = a & 0x1fffffffu;
    const bool external = a < 0xe0000000;
    if (external && p >> 26 == 3) { store(ram, p & (ramSize-1), w, v); return; }
    if (external && p >= 0x00800000 && p < 0x01000000) { store(soundRam,p & 0x1fffff,w,v); return; }
    if (external && p >= 0x00700000 && p < 0x00708000) {
        if (p == 0x00702c00 && w == 4) soundControl_ = v;
        calmUntil_ = 0;
        if (soundCpu) { soundCpu->writeRegister(p & 0x7fff, w, v); return; }
        if (p == 0x00702c00 && w == 4) return;
        unsupported(a,w,true);
    }
    if (external && p < bootRomEnd) return; // the boot ROM keeps what it has
    if (external && p >> 26 == 1) {
        dirtyVram(vramOffset(p)); store(vram,vramOffset(p),w,v); ++vramWrites; return;
    }
    if (a >= 0x7c000000 && a < 0x80000000) {
        if (ccr_ & 0x20)
            for (unsigned i = 0; i < w; ++i) onChipRam_[onChipOffset(a) + i] = uint8_t(v >> (8 * i));
        return;
    }
    if (external && p >> 26 == 4) {
        if (w != 4) unsupported(a,w,true);
        if (p & 0x01000000) textureWrite(p, w, v);
        else taWrite(p, v);
        return;
    }
    if ((a & 0xfc000000) == 0xe0000000 && w == 4) { queues_[(a >> 2)&15] = v; return; }
    if (a >= 0xf0000000 && a < 0xf8000000) return;
    // From here on: registers that can start a device or change the interrupt level.
    if (p >= tmu && p <= tmu + 40) runTimers(); // up to now with the old setting
    calmUntil_ = 0;
    if (p == 0x1f000010 && w == 4) {
        if (v & 1) unsupported(a,w,true); // MMU translation is outside this boot path.
        mmucr_ = v & ~4u;
        return;
    }
    if (p == 0x1f00001c && w == 4) { ccr_ = v & ~0x808u; return; }
    if ((p == 0x1f000038 || p == 0x1f00003c) && w == 4) { qacr_[(p >> 2)&1] = v & 0x1c; return; }
    if (p >= 0x1f000000 && p < 0x1f000038 && w == 4 && p != 0x1f000010 && p != 0x1f00001c && p != 0x1f000028) {
        ccn_[(p & 0x3f) / 4] = v;
        return;
    }
    if (p == 0x1f80002c && w == 4) { pctra_ = v; return; }
    if (p == 0x1f800030 && w == 2) { pdtra_ = v; return; }
    if (p >= intc && p <= intc + 12 && !(p & 3) && w == 2) { intc_[(p-intc)/4] = v; return; }
    if (p == 0x1fe80020 && w == 2) { scifFcr_ = uint16_t(v); return; }
    if (p >= 0x1fa00000 && p <= 0x1fa00040 && w == 4) { dmac_[(p-0x1fa00000)/4] = v; return; }
    if (p == tmu && w == 1) { timerOutput_ = uint8_t(v & 1); return; }
    if (p == tmu + 4 && w == 1) { timerStart_ = uint8_t(v & 7); return; }
    if (p >= tmu+8 && p <= tmu+40) {
        auto& channel = timers_[(p-tmu-8)/12];
        switch ((p-tmu-8)%12) {
        case 0: if (w == 4) { channel.reload = v; return; } break;
        case 4: if (w == 4) { channel.count = v; channel.remainder = 0; return; } break;
        case 8: if (w == 2) {
            channel.control = uint16_t((v & 0xff) | (channel.control & v & 0x100));
            channel.remainder = 0;
            return;
        } break;
        }
    }
    if (external && p >= sb && p < pvrEnd && w == 4) {
        if (p >= pvr) ++videoWrites;
        if (p == irqStatus || p == irqStatus + 8) { holly(p) &= ~v; return; }
        if (p == irqStatus + 4 || p == pvr || p == pvr+4 || p == spgStatus || p == sb+0x9c) return;
        if (p == pvr + 0x08) { if (v & 1) { ta_.init(); taWords_ = 0; } return; } // SOFTRESET keeps its value
        if (p == c2dTrigger) { holly(p) = v & 1; if (v & 1) channel2Dma(); return; }
        if (p == mapleTrigger) {
            if ((v & 1) && (holly(mapleEnable) & 1) && !(holly(p) & 1)) { holly(p) = 1; mapleDma(); }
            return;
        }
        if (p >= g2Base && p < g2End && (p & 0x1f) == 0x18) {
            holly(p) = v & 1;
            if (v & 1) g2Dma((p - g2Base) / 0x20);
            return;
        }
        if (p == startRenderReg) { startRender(); yuvInit(); return; }
        if (p == pvr + 0x148 || p == pvr + 0x14c) { holly(p) = v; yuvInit(); return; }
        if (p == pvr + 0x150) return; // TA_YUV_TEX_CNT is read-only
        if (p == taListInit) {
            if (v >> 31) {
                ta_.init();
                taWords_ = 0;
                holly(taNextOpb) = holly(taNextOpbInit);
                holly(taItpCurrent) = holly(taIspBase);
            }
            return;
        }
        if (p == taListCont) return;
        holly(p) = v;
        return;
    }
    unsupported(a,w,true);
}

void BootBus::yuvInit() {
    yuvX_ = yuvY_ = yuvFill_ = 0;
    yuvDest_ = holly(pvr + 0x148) & (vramSize - 1);
    holly(pvr + 0x150) = 0;
    const uint32_t ctrl = holly(pvr + 0x14c);
    yuvWidth_ = ((ctrl & 63) + 1) * 16;
    yuvHeight_ = (((ctrl >> 8) & 63) + 1) * 16;
    yuvBlocks_ = (yuvWidth_ / 16) * (yuvHeight_ / 16);
}

void BootBus::yuvWrite(uint32_t v) {
    const uint32_t ctrl = holly(pvr + 0x14c);
    if (ctrl & (1u << 16)) unsupported(pvr + 0x14c, 4, true); // 4:2:2 input macroblocks
    if (ctrl & (1u << 24)) unsupported(pvr + 0x14c, 4, true); // one texture per macroblock
    if (!yuvBlocks_) return;
    if (holly(pvr + 0x150) == yuvBlocks_) yuvInit();
    for (int i = 0; i < 4; ++i) yuvBlock_[yuvFill_++] = uint8_t(v >> (8 * i));
    if (yuvFill_ == yuvBlock_.size()) { yuvMacroblock(); yuvFill_ = 0; }
}

// Same layout as the reference: U, Y0, V, Y1 per texel pair, written through
// the 64-bit texture path at TA_YUV_TEX_BASE with a row pitch of the frame width.
void BootBus::yuvMacroblock() {
    const uint8_t* uv = yuvBlock_.data();
    const uint8_t* y = yuvBlock_.data() + 128;
    auto put = [&](uint32_t offset, uint8_t value) { dirtyVram(vramOffset(0x04000000u | ((yuvDest_ + offset) & (vramSize - 1)))); vram[vramOffset(0x04000000u | ((yuvDest_ + offset) & (vramSize - 1)))] = value; };
    const struct { uint32_t uv, y, out; } quads[4] = {
        {0, 0, 0}, {4, 64, 16}, {32, 128, yuvWidth_ * 16}, {36, 192, yuvWidth_ * 16 + 16}};
    for (const auto& q : quads) {
        for (uint32_t row = 0; row < 8; row += 2) {
            for (uint32_t col = 0; col < 8; col += 2) {
                const uint8_t u = uv[q.uv + (row / 2) * 8 + col / 2], v = uv[q.uv + (row / 2) * 8 + col / 2 + 64];
                const uint8_t* yy = y + q.y + row * 8 + col;
                const uint32_t o0 = q.out + row * yuvWidth_ * 2 + col * 2, o1 = o0 + yuvWidth_ * 2;
                put(o0, u); put(o0 + 1, yy[0]); put(o0 + 2, v); put(o0 + 3, yy[1]);
                put(o1, u); put(o1 + 1, yy[8]); put(o1 + 2, v); put(o1 + 3, yy[9]);
            }
        }
    }
    ++holly(pvr + 0x150);
    yuvDest_ += 32;
    yuvX_ += 16;
    if (yuvX_ == yuvWidth_) {
        yuvDest_ += 15 * yuvWidth_ * 2;
        yuvX_ = 0;
        yuvY_ += 16;
        if (yuvY_ == yuvHeight_) yuvY_ = 0;
    }
    vramWrites += 384;
    if (holly(pvr + 0x150) == yuvBlocks_) raise(1u << 6);
}

void BootBus::taWrite(uint32_t p, uint32_t v) {
    if (p & 0x00800000) { yuvWrite(v); return; }
    taUnit_[taWords_++] = v;
    if (taWords_ < 8) return;
    taWords_ = 0;
    raise(ta_.write(taUnit_.data()));
}

void BootBus::textureWrite(uint32_t p, unsigned w, uint32_t v) {
    const bool path64 = p & 0x02000000 ? holly(lmMode1) == 0 : holly(lmMode0) == 0;
    const uint32_t target = (p & 0x00ffffff) | (path64 ? 0x04000000u : 0x05000000u);
    dirtyVram(vramOffset(target));
    store(vram, vramOffset(target), w, v);
    ++vramWrites;
}

void BootBus::channel2Dma() {
    if ((dmac_[16] & 0x8307) != 0x8201) unsupported(c2dTrigger, 4, true);
    uint32_t src = dmac_[8] & 0x1fffffe0;
    uint32_t dst = holly(c2dStart) & 0x01ffffe0;
    uint32_t len = holly(c2dLength);
    if (src >> 26 != 3) unsupported(dmac_[8], 4, false);
    if (!(dst & 0x01000000)) {
        for (uint32_t i = 0; i < len; i += 4) taWrite(0x10000000 | dst, load(ram, (src + i) & (ramSize-1), 4));
    } else {
        for (uint32_t i = 0; i < len; i += 4) textureWrite(0x10000000 | (dst + i), 4, load(ram, (src + i) & (ramSize-1), 4));
        holly(c2dStart) = dst + len;
    }
    dmac_[11] |= 2;   // CHCR2.TE
    dmac_[10] = 0;    // DMATCR2
    holly(c2dTrigger) = 0;
    holly(c2dLength) = 0;
    raise(irqCh2);
}

void BootBus::g2Dma(unsigned ch) {
    const uint32_t base = g2Base + ch * 0x20;
    if (!(holly(base + 0x14) & 1)) { holly(base + 0x18) = 0; return; }
    uint32_t g2 = holly(base), system = holly(base + 4);
    const uint32_t lenReg = holly(base + 8), len = lenReg & 0x7fffffff;
    if (holly(base + 0xc) & 1) unsupported(base + 0xc, 4, true); // G2 to system RAM is not used here.
    for (uint32_t i = 0; i < len; i += 4) write32(0xa0000000 | ((g2 + i) & 0x1fffffff), read32(0xa0000000 | ((system + i) & 0x1fffffff)));
    holly(base + 0x14) = lenReg >> 31 ? 0 : 1;
    holly(base) = g2 + len;
    holly(base + 4) = system + len;
    holly(base + 8) = 0;
    holly(base + 0x18) = 0;
    raise(irqAicaDma << ch);
}

std::vector<uint32_t> BootBus::mapleReply(uint32_t bus, const uint32_t* in, uint32_t words) {
    // Port A holds a standard controller; a memory card in its first
    // expansion slot when one is attached (IB11). Other ports are empty.
    const uint32_t header = in[0], command = header & 0xff, reci = (header >> 8) & 0xff;
    const uint32_t send = (header >> 16) & 0xff;
    const bool present = pad ? pad->connected(bus) : bus == 0;
    if (present && bus == 0 && vmu && (reci & 0x1f) == 0x01)
        return vmu->reply(in, words, clockSeconds());
    if (!present || !(reci & 0x20)) return {0xffffffffu};
    std::vector<uint32_t> out(1);
    uint32_t response = 0xfd;
    auto bytes = [&](std::string_view s, size_t n, std::vector<uint8_t>& b) {
        for (size_t i = 0; i < n; ++i) b.push_back(i < s.size() ? uint8_t(s[i]) : uint8_t(' '));
    };
    if (command == 1 || command == 2) {
        std::vector<uint8_t> b;
        auto w32 = [&](uint32_t x) { for (int i = 0; i < 4; ++i) b.push_back(uint8_t(x >> (8*i))); };
        w32(0x01000000); w32(0xfe060f00); w32(0); w32(0);
        b.push_back(0xff); b.push_back(0);
        bytes("Dreamcast Controller", 30, b);
        bytes("Produced By or Under License From SEGA ENTERPRISES,LTD.", 60, b);
        b.push_back(0xae); b.push_back(0x01); b.push_back(0xf4); b.push_back(0x01);
        if (command == 2)
            bytes("Version 1.010,1998/09/28,315-6211-AB   ,Analog Module : The 4th Edition.5/8  +DF", 80, b);
        for (size_t i = 0; i < b.size(); i += 4)
            out.push_back(b[i] | b[i+1] << 8 | b[i+2] << 16 | uint32_t(b[i+3]) << 24);
        response = command == 1 ? 5 : 6;
    } else if (command == 9) {
        out.push_back(0x01000000);
        // Buttons (DPad2, C, D and Z are absent on the standard controller),
        // right and left triggers, then the X/Y stick and two unused axes.
        const port::PadState st = pad ? pad->poll(bus) : port::PadState{};
        out.push_back(((~uint32_t(st.buttons)) & 0xffffu) | 0xf901u | uint32_t(st.triggerR) << 16 | uint32_t(st.triggerL) << 24);
        out.push_back(uint32_t(st.stickX) | uint32_t(st.stickY) << 8 | 0x80800000u);
        response = 8;
    } else if (command == 3 || command == 4) {
        response = 7;
    }
    (void)words;
    const uint32_t attached = (bus == 0 && vmu) ? 0x01u : 0u;
    out[0] = response | send << 8 | (0x20u | attached) << 16 | uint32_t(out.size() - 1) << 24;
    return out;
}

void BootBus::mapleDma() {
    uint32_t addr = holly(mapleStart) & 0x1fffffe0;
    uint32_t in = 0, outBytes = 0;
    mapleOut_.clear();
    for (bool last = false; !last;) {
        const uint32_t h1 = read32(0xa0000000 | addr), h2 = read32(0xa0000000 | (addr + 4)) & 0x1fffffe0;
        last = h1 >> 31;
        const uint32_t words = (h1 & 0xff) + 1, op = (h1 >> 8) & 7, bus = (h1 >> 16) & 3;
        if (op == 0) {
            std::vector<uint32_t> frame(words);
            for (uint32_t i = 0; i < words; ++i) frame[i] = read32(0xa0000000 | (addr + 8 + 4*i));
            auto reply = mapleReply(bus, frame.data(), words);
            in += words * 4 + 3;
            if (reply.size() > 1 || reply[0] != 0xffffffffu) outBytes += uint32_t(reply.size()) * 4 + 3;
            mapleOut_.emplace_back(h2, std::move(reply));
            addr += (2 + words) * 4;
        } else {
            if (op == 3) ++in;
            addr += 4;
        }
    }
    schedule(std::min<uint64_t>(mapleCycles(in, outBytes), secondCycles), evMapleDone);
}

BootBus::~BootBus() {
    if (renderJob_.valid()) renderJob_.wait();
}

void BootBus::completeRender(const pvr::RenderStats& stats, double seconds) {
    renderSeconds += seconds;
    textureSeconds += stats.textureSeconds;
    ++renders;
    if (onRender) onRender(stats);
}

void BootBus::keepHigh(std::vector<uint32_t>& rgba, const pvr::RenderStats& stats,
                       const pvr::RegisterRead& regs) {
    uint32_t first = 0, last = 0;
    if (!pvr::frameWriteRange(regs, stats, first, last)) {
        for (auto& k : high_) k.valid = false;
        return;
    }
    dropHigh(first, last);
    if (rgba.empty() && !renderKept_) return;
    // The place of a discarded picture, or of the oldest one.
    auto& kept = *std::min_element(high_.begin(), high_.end(), [](const KeptHigh& a, const KeptHigh& b) {
        return a.valid != b.valid ? !a.valid : a.frame.serial < b.frame.serial;
    });
    kept.frame.rgba.swap(rgba);
    kept.frame.width = (stats.width + 2 * stats.side) * stats.highScale;
    kept.frame.height = stats.height * stats.highScale;
    kept.frame.scale = stats.highScale;
    kept.frame.side = stats.side;
    kept.frame.address = first;
    kept.frame.serial = ++highSerial_;
    kept.id = renderKept_ ? kept.frame.serial : 0;
    kept.middleFrom = 0;
    if (renderKept_) lastPicture_ = kept.id;
    middlesRefused += std::exchange(middle_.refused, false);
    if (std::exchange(middle_.drawn, false)) {
        kept.middleFrom = middle_.from;
        kept.middle.rgba.swap(middle_.high);
        kept.middle.width = (middle_.stats.width + 2 * middle_.stats.side) * middle_.stats.highScale;
        kept.middle.height = middle_.stats.height * middle_.stats.highScale;
        kept.middle.scale = middle_.stats.highScale;
        kept.middle.side = middle_.stats.side;
        kept.middle.address = first;
        kept.middle.serial = ++highSerial_;
        if (kept.middle.rgba.empty()) {
            if (middleVram_.size() != vram.size()) middleVram_.assign(vram.size(), 0);
            pvr::writeFrame(regs, middleVram_, middle_.pixels, middle_.stats);
        }
        ++middles;
        middleSeconds += middle_.seconds;
    }
    kept.first = first;
    kept.last = last;
    kept.valid = true;
}

void BootBus::prepareMiddle(const std::shared_ptr<const pvr::DisplayList>& list, const pvr::RegisterRead& regs) {
    middle_.before.reset();
    middle_.drawn = middle_.refused = false;
    const uint32_t clip = regs(pvr + 0x13c); // TA_GLOB_TILE_CLIP
    renderScreen_ = (clip & 63) == 19 && ((clip >> 16) & 15) == 14 && !(regs(pvr + 0x060) & 0x01000000u); // 640x480, FB_W_SOF1
    renderKept_ = renderScreen_ && renderMiddle.load();
    if (!renderKept_) {
        if (renderScreen_) lastList_.reset();
        return;
    }
    const uint64_t took = fields - lastListField_;
    ++pictureFields[took < pictureFields.size() ? took : 0];
    if (lastList_ && lastPicture_ && took >= 2 && took <= 4) {
        middle_.before = lastList_;
        middle_.from = lastPicture_;
    }
    lastList_ = list;
    lastListField_ = fields;
    lastPicture_ = 0; // until this render ends
}

void BootBus::drawMiddle(const pvr::DisplayList& list, const pvr::RegisterRead& regs, const std::vector<uint8_t>& memory,
                         const pvr::RenderStats& real, const native::render::Quality& quality, const pvr::RenderEdit& edit,
                         uint32_t side) {
    if (!middle_.before || real.fallbacks) return;
    const auto started = std::chrono::steady_clock::now();
    if (const auto between = pvr::middleOf(*middle_.before, list)) {
        middle_.stats = pvr::renderPixels(*between, regs, memory, renderBackend, middle_.pixels, quality, &middle_.high, edit, side,
                                          renderTextures);
        // The same kind of picture as the game's, or none.
        middle_.drawn = !middle_.stats.fallbacks && middle_.stats.highScale == real.highScale && middle_.stats.side == real.side;
    } else {
        middle_.refused = true;
    }
    middle_.before.reset();
    middle_.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
}

void BootBus::finishRender(unsigned reason) {
    if (!renderPending_) return;
    ++renderJoins[reason & 3];
    const auto waitStart = std::chrono::steady_clock::now();
    renderJob_.get();
    renderWaitSeconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - waitStart).count();
    renderPending_ = false;
    const auto regs = [this](uint32_t r) {
        const uint32_t i = (r - pvr) / 4;
        return i < renderRegs_.size() ? renderRegs_[i] : 0u;
    };
    pvr::writeFrame(regs, vram, renderPixels_, renderStats_);
    if (renderAnywhere_) std::fill(vramDirty_.begin(), vramDirty_.end(), uint8_t(1));
    else for (uint32_t at = renderFirst_ / vramPage; at * vramPage < renderLast_; ++at) vramDirty_[at] = 1;
    keepHigh(renderHigh_, renderStats_, regs);
    completeRender(renderStats_, renderJobSeconds_);
    if (displayPending_) {
        displayPending_ = false;
        showDisplay(displayPendingField_, displayOdd_, displayRegs_);
    }
}

void BootBus::showDisplay(uint64_t field, bool odd, const std::array<uint32_t, 0x800>& regs) {
    if (!onDisplay) return;
    displayField = field;
    onDisplay(odd, [&regs](uint32_t r) {
        const uint32_t i = (r - pvr) / 4;
        return i < regs.size() ? regs[i] : 0u;
    });
}

void BootBus::copyVram() {
    if (renderVram_.size() != vram.size()) renderVram_ = vram;
    else for (size_t i = 0; i < vramDirty_.size(); ++i)
        if (vramDirty_[i]) std::memcpy(renderVram_.data() + i * vramPage, vram.data() + i * vramPage, vramPage);
    std::fill(vramDirty_.begin(), vramDirty_.end(), uint8_t(0));
}

void BootBus::startRender() {
    finishRender(1);
    const auto list = std::make_shared<const pvr::DisplayList>(ta_.take());
    ta_.init();
    if (onDisplayList) onDisplayList(*list);
    pvr::RenderEdit edit = editRender ? editRender() : pvr::RenderEdit{};
    schedule(4096 + 450000, evRenderDone);
    if (!asyncRender) {
        const auto started = std::chrono::steady_clock::now();
        const auto read = [this](uint32_t r) { return holly(r); };
        std::vector<uint32_t> pixels, high;
        prepareMiddle(list, read);
        const auto stats = pvr::renderPixels(*list, read, vram, renderBackend, pixels, renderQuality(), &high, edit,
                                             renderSide.load(), renderTextures);
        drawMiddle(*list, read, vram, stats, renderQuality(), edit, renderSide.load());
        pvr::writeFrame(read, vram, pixels, stats);
        std::fill(vramDirty_.begin(), vramDirty_.end(), uint8_t(1));
        keepHigh(high, stats, read);
        completeRender(stats, std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count());
        return;
    }
    // The frame reads a copy of VRAM and of the PVR registers taken now.
    for (uint32_t i = 0; i < renderRegs_.size(); ++i) renderRegs_[i] = holly(pvr + 4 * i);
    copyVram();
    const auto regs = [this](uint32_t r) {
        const uint32_t i = (r - pvr) / 4;
        return i < renderRegs_.size() ? renderRegs_[i] : 0u;
    };
    pvr::RenderStats size;
    {
        const uint32_t clip = regs(pvr + 0x13c); // TA_GLOB_TILE_CLIP
        size.width = ((clip & 63) + 1) * 32;
        size.height = (((clip >> 16) & 15) + 1) * 32;
    }
    renderAnywhere_ = !pvr::frameWriteRange(regs, size, renderFirst_, renderLast_);
    renderJobQuality_ = renderQuality();
    renderJobSide_ = renderSide.load();
    prepareMiddle(list, regs);
    renderPending_ = true;
    renderJob_ = std::async(std::launch::async, [this, regs, list, edit = std::move(edit)] {
        const auto started = std::chrono::steady_clock::now();
        renderStats_ = pvr::renderPixels(*list, regs, renderVram_, renderBackend, renderPixels_, renderJobQuality_,
                                         &renderHigh_, edit, renderJobSide_, renderTextures);
        drawMiddle(*list, regs, renderVram_, renderStats_, renderJobQuality_, edit, renderJobSide_);
        renderJobSeconds_ = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    });
}

void BootBus::runEvent(uint32_t kind) {
    if (kind == evMapleDone) {
        for (const auto& [addr, data] : mapleOut_)
            for (size_t i = 0; i < data.size(); ++i) write32(0xa0000000 | (addr + 4 * uint32_t(i)), data[i]);
        mapleOut_.clear();
        holly(mapleTrigger) = 0;
        raise(irqMaple);
    } else if (kind == evRenderDone) {
        raise(irqRenderDone);
    }
}

void BootBus::prefetch(uint32_t a) {
    if ((a & 0xfc000000) != 0xe0000000) return;
    const unsigned queue = (a >> 5) & 1;
    const uint32_t target = (qacr_[queue] << 24) | (a & 0x03ffffe0);
    if (target >> 26 == 4 && !(target & 0x01800000) && !taWords_ && !onAccess) { // a whole unit for the TA
        raise(ta_.write(&queues_[8 * queue]));
        return;
    }
    for (unsigned i=0; i<8; ++i) write32(target+4*i, queues_[8*queue+i]);
}

void BootBus::timerStartChannel0() {
    // The SDK's setup, in its order: output control off, channel 0 stopped, divider 64 of the
    // peripheral clock, reload and count 0xffffffff, channel 0 started.
    runTimers();
    timerOutput_ = 0;
    timerStart_ = uint8_t(timerStart_ & ~1u);
    auto& t = timers_[0];
    t.control = uint16_t((2 & 0xff) | (t.control & 2 & 0x100));
    t.remainder = 0;
    t.reload = 0xffffffffu;
    t.count = 0xffffffffu;
    t.remainder = 0;
    timerStart_ = uint8_t(timerStart_ | 1u);
    calmUntil_ = 0;
}

void BootBus::g2DmaStart(unsigned ch, uint32_t g2Address, uint32_t systemAddress, uint32_t length, uint32_t direction,
                         uint32_t trigger) {
    if (ch > 3) throw std::runtime_error("G2 DMA channel out of range");
    const uint32_t base = g2Base + ch * 0x20;
    holly(base + 0x14) = 0;
    holly(base) = g2Address;
    holly(base + 4) = systemAddress;
    holly(base + 8) = length;
    holly(base + 0xc) = direction;
    holly(base + 0x10) = trigger;
    holly(base + 0x14) = 1;
    holly(base + 0x18) = 1;
    calmUntil_ = 0;
    g2Dma(ch);
}

uint32_t BootBus::soundAreaRead(uint32_t a, unsigned w) {
    const uint32_t p = a & 0x1fffffffu;
    if (p < 0x00600000u || p >= 0x02000000u) throw std::runtime_error("sound area read outside the G2 area");
    return read(a, w);
}

void BootBus::soundAreaWrite(uint32_t a, unsigned w, uint32_t v) {
    const uint32_t p = a & 0x1fffffffu;
    if (p < 0x00600000u || p >= 0x02000000u) throw std::runtime_error("sound area write outside the G2 area");
    write(a, w, v);
}

void BootBus::mapleTransfer(uint32_t frames) {
    holly(mapleStart) = frames;
    calmUntil_ = 0;
    if ((holly(mapleEnable) & 1) && !(holly(mapleTrigger) & 1)) {
        holly(mapleTrigger) = 1;
        mapleDma();
    }
}

uint32_t BootBus::irqNormalStatus() {
    uint32_t v = holly(irqStatus) & 0x3fffffff;
    if (holly(irqStatus + 4)) v |= 1u << 30;
    if (holly(irqStatus + 8)) v |= 1u << 31;
    return v;
}

void BootBus::irqAcknowledge(uint32_t bits) {
    holly(irqStatus) &= ~bits;
    calmUntil_ = 0;
}

uint32_t BootBus::timerCount0() {
    runTimers();
    return timers_[0].count;
}

void BootBus::runTimers() {
    const uint64_t elapsed = cycles_ - timersAt_;
    timersAt_ = cycles_;
    if (!elapsed) return;
    for (unsigned i = 0; i < timers_.size(); ++i) {
        auto& t = timers_[i];
        const unsigned source = t.control & 7;
        if (!(timerStart_ & (1u << i)) || source >= 5) continue;
        const unsigned shift = 4 + 2 * source; // divider 16 << (2 * source)
        const uint64_t total = uint64_t(t.remainder) + elapsed;
        const uint64_t ticks = total >> shift;
        t.remainder = unsigned(total & ((1u << shift) - 1));
        if (ticks <= t.count) t.count -= uint32_t(ticks);
        else {
            t.control |= 0x100;
            t.count = t.reload - uint32_t((ticks - t.count - 1) % (uint64_t(t.reload) + 1));
        }
    }
}

// The devices up to the current cycle, then the next cycle at which one of them can
// act. The caller added the `n` cycles of the last block; nothing was due before it.
void BootBus::runDevices(unsigned n) {
    const uint64_t before = cycles_ - n;
    if (soundCpu) {
        const uint64_t elapsed = cycles_ - soundAt_;
        soundPhase_ += uint32_t(elapsed);
        if (soundPhase_ >= sampleCycles) { // a sample boundary: measured
            soundPhase_ %= sampleCycles;
            const auto started = std::chrono::steady_clock::now();
            soundCpu->run(elapsed);
            soundSeconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        } else soundCpu->run(elapsed);
        holly(irqStatus + 4) = soundCpu->mainInterrupt() ? 2u : 0u;
    }
    soundAt_ = cycles_;
    while (const auto kind = events_.takeDue(cycles_)) runEvent(uint32_t(*kind));
    runTimers();
    // Line interrupts: the cycle of each line inside the field, recomputed
    // only when SPG_VBLANK_INT or the line count changes.
    const uint32_t lines = lineCount(), lineRegister = holly(spgInterrupt);
    if (lineRegister != spgKey_ || lines != spgLines_) {
        spgKey_ = lineRegister;
        spgLines_ = lines;
        for (unsigned i = 0; i < 2; ++i) {
            const uint32_t line = (lineRegister >> (16 * i)) & 1023;
            spgAt_[i] = line >= lines ? UINT64_MAX : (uint64_t(line) * fieldCycles + lines - 1) / lines;
        }
    }
    for (unsigned i=0; i<2; ++i) {
        if (spgAt_[i] == UINT64_MAX) continue;
        uint64_t due = fieldStart_ + spgAt_[i];
        if (due <= before) due += fieldCycles;
        if (due <= cycles_) raise(8u << i);
    }
    // Field boundary: display callback with the parity of the field just started.
    if (cycles_ >= fieldStart_ + fieldCycles) startField();

    unsigned priority = 0;
    uint32_t event = 0;
    for (unsigned i = 0; i < timers_.size(); ++i) {
        if ((timers_[i].control & 0x120) != 0x120) continue;
        const unsigned level = (intc_[1] >> (12 - i * 4)) & 15;
        if (level > priority) { priority = level; event = 0x400 + i * 0x20; }
    }
    for (unsigned level : {6u,4u,2u}) {
        if (level <= priority) break;
        const uint32_t mask = irqMask2 + 0x10 * (level/2-1);
        const uint32_t pending = (holly(irqStatus) & holly(mask)) | (holly(irqStatus + 4) & holly(mask + 4)) |
                                 (holly(irqStatus + 8) & holly(mask + 8));
        if (pending) { priority = level; event = 0x3e0-0x20*level; break; }
    }
    irqPriority_ = priority;
    irqEvent_ = event;

    calmUntil_ = fieldStart_ + fieldCycles;
    const auto until = [this](uint64_t cycle) { calmUntil_ = std::min(calmUntil_, cycle); };
    if (soundCpu) until(cycles_ + sampleCycles - soundPhase_);
    if (const auto next = events_.next()) until(*next);
    for (unsigned i = 0; i < timers_.size(); ++i) {
        const auto& t = timers_[i];
        const unsigned source = t.control & 7;
        if ((timerStart_ & (1u << i)) && source < 5)
            until(cycles_ + ((uint64_t(t.count) + 1) << (4 + 2 * source)) - t.remainder);
    }
    for (const uint64_t at : spgAt_) {
        if (at == UINT64_MAX) continue;
        const uint64_t due = fieldStart_ + at;
        until(due > cycles_ ? due : due + fieldCycles);
    }
}

// Whether a display with these registers reads VRAM in [first, last).
bool BootBus::shows(const std::array<uint32_t, 0x800>& regs, uint32_t first, uint32_t last) {
    constexpr uint32_t longest = 640 * 480 * 4;
    for (const uint32_t r : {regs[0x050 / 4], regs[0x054 / 4]}) { // FB_R_SOF1, FB_R_SOF2
        const uint32_t from = r & 0x7fffff;
        const uint32_t size = regs[0x05c / 4]; // FB_R_SIZE: words shown per line and to the next one, lines
        const uint64_t line = uint64_t(((size & 0x3ff) + 1) + ((size >> 20) & 0x3ff)) * 4;
        const uint64_t to = from + std::min<uint64_t>(line * (((size >> 10) & 0x3ff) + 1), longest);
        if (from < last && to > first) return true;
    }
    return false;
}

void BootBus::startField() {
    fieldStart_ += fieldCycles;
    ++fieldIndex_;
    ++fields;
    const bool odd = (fieldIndex_ & 1) != 0;
    if (onVblank) {
        finishRender(2); // the callback reads VRAM now
        onVblank(odd);
    }
    if (!onDisplay) return;
    if (displayPending_) finishRender(2); // at most one field late
    std::array<uint32_t, 0x800> regs;
    for (uint32_t i = 0; i < regs.size(); ++i) regs[i] = holly(pvr + 4 * i);
    // With the pictures in between, each field is reported at its start: two reported together would lose one.
    const bool atOnce = renderMiddle.load();
    if (atOnce && renderPending_ && (renderAnywhere_ || shows(regs, renderFirst_, renderLast_))) finishRender(2);
    if (renderPending_ && !atOnce) {
        displayPending_ = true;
        displayOdd_ = odd;
        displayPendingField_ = fields;
        displayRegs_ = regs;
    } else {
        showDisplay(fields, odd, regs);
    }
}

void BootBus::acceptInterrupt(hh::sh4::Sh4State& s) {
    intevt_ = irqEvent_;
    s.ssr = s.sr;
    s.spc = s.pc;
    s.sgr = s.r[15];
    s.set_sr(s.sr | hh::sh4::kSrBL | hh::sh4::kSrRB | hh::sh4::kSrMD);
    s.pc = s.vbr + 0x600;
}

} // namespace ib::boot
