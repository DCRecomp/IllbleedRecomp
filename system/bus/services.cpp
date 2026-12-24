// SPDX-License-Identifier: MIT
#include "services.hpp"

namespace ib::boot {
namespace {
bool in(uint32_t a, uint32_t lo, uint32_t hi) { return a >= lo && a < hi; }
}

bool serviceOwns(uint32_t id, uint32_t a) {
    const bool p4 = a >= 0xe0000000u;
    const uint32_t p = p4 ? a : (a & 0x1fffffffu);
    switch (Service(id)) {
    case Service::Timer: return p4 && in(p, 0xffd80000u, 0xffd80030u);
    case Service::Clock: return in(p, 0x00710000u, 0x0071000cu);
    case Service::SoundControl: return p == 0x00702c00u;
    case Service::SystemInfo: return p == 0x005f689cu || in(p, 0x00600000u, 0x00600008u) || in(p, 0x01000000u, 0x02000000u);
    case Service::Cable: return p4 && in(p, 0xff80002cu, 0xff800034u);
    case Service::Serial: return p4 && in(p, 0xffe80000u, 0xffe80100u);
    case Service::Interrupts: return in(p, 0x005f6900u, 0x005f6a00u);
    case Service::BusFifo: return p == 0x005f688cu;
    case Service::ListDma: return in(p, 0x005f6800u, 0x005f6824u) || (p4 && in(p, 0xffa00000u, 0xffa00044u));
    case Service::G1: return in(p, 0x005f7400u, 0x005f7500u);
    case Service::G2: return in(p, 0x005f7800u, 0x005f7900u) || in(p, 0x00700000u, 0x02000000u);
    case Service::Maple: return in(p, 0x005f6c00u, 0x005f6d00u);
    case Service::VideoInterface: return in(p, 0x005f7c00u, 0x005f7d00u);
    case Service::Video: return in(p, 0x005f8000u, 0x005fa000u);
    case Service::TextureMemory: return !p4 && (p >> 26) == 1;
    case Service::InterruptLevels: return p4 && in(p, 0xffd00000u, 0xffd00010u);
    case Service::SystemBus: return in(p, 0x005f6840u, 0x005f6900u) && p != 0x005f688cu && p != 0x005f689cu;
    case Service::SystemInit:
        return in(p, 0x005f6800u, 0x005fa000u) || (p4 && (in(p, 0xff000000u, 0xff000048u) || in(p, 0xffa00000u, 0xffa00044u)));
    case Service::Cache: return p4 && in(p, 0xff000000u, 0xff000048u);
    case Service::SoundMemory: return in(p, 0x00700000u, 0x00710000u) || in(p, 0x00800000u, 0x01000000u);
    }
    return false;
}

const char* serviceName(uint32_t id) {
    static const char* const names[] = {"?", "timer", "clock", "sound control", "system info", "cable", "serial",
                                        "interrupts", "bus FIFO", "list DMA", "G1", "G2", "Maple", "video interface",
                                        "video", "texture memory", "interrupt levels", "system bus", "system init",
                                        "sound memory", "cache"};
    return id < sizeof names / sizeof names[0] ? names[id] : "?";
}

} // namespace ib::boot
