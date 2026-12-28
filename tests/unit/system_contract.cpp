// SPDX-License-Identifier: MIT
// IB15.5: the native services contract. Compiled game code reaches the devices only
// through native service sites (serviceRead/serviceWrite with the service that owns the
// address). Anything else is an error in the tests (strictContract); the game serves and counts it.
#include "system/bus/boot_bus.hpp"
#include "system/bus/services.hpp"
#include "system/firmware/boot_firmware.hpp"

#include <cstdio>
#include <stdexcept>
#include <string_view>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::printf("FAIL: %s\n", what); ++failures; }
}
template <typename F>
bool throws(F&& f) {
    try { f(); } catch (const std::runtime_error&) { return true; }
    return false;
}
constexpr uint32_t id(ib::boot::Service s) { return uint32_t(s); }
}

int main() {
    using ib::boot::Service;
    ib::boot::BootBus bus;
    bus.strictContract = true;
    bus.guestAccess = true; // compiled game code
    check(throws([&] { (void)bus.read32(0xa05f6900); }), "plain device read of game code is refused");
    check(throws([&] { bus.write32(0xa05f6910, 0); }), "plain device write of game code is refused");
    check(throws([&] { (void)bus.read16(0xa0000000); }), "BIOS reads are refused (the product has no BIOS)");
    check(bus.outsideContract == 3, "every refused access is counted");
    check(!throws([&] { bus.write32(0x8c000000, 1); (void)bus.read32(0x8c000000); }), "main RAM is not a device");
    check(!throws([&] { (void)bus.serviceRead(id(Service::Interrupts), 4, 0xa05f6900); }),
          "the interrupts service reads SB_ISTNRM");
    check(!throws([&] { bus.serviceWrite(id(Service::Interrupts), 4, 0xa05f6910, 0); }),
          "the interrupts service writes SB_IML2NRM");
    check(!throws([&] { bus.serviceWrite(id(Service::Video), 4, 0xa05f8400, 0); }), "the video service writes the fog table");
    check(throws([&] { (void)bus.serviceRead(id(Service::Timer), 4, 0xa05f6900); }),
          "a service cannot reach another service's register");
    check(throws([&] { bus.serviceWrite(id(Service::Maple), 4, 0xffd80008, 0); }), "nor a P4 register it does not own");
    check(!throws([&] { bus.serviceWrite(id(Service::SystemInit), 4, 0x8c000010, 7); }),
          "a service site that reaches memory makes a plain memory access");
    check(bus.read32(0x8c000010) == 7, "and the memory holds the value");
    check(bus.serviceRead(id(Service::SystemInfo), 4, 0xa05f689c) == 0xb, "system info: the SB revision");
    check(bus.serviceCalls == 5, "service operations are counted");
    check(std::string_view(ib::boot::serviceName(id(Service::Cache))) == "cache", "services have names");
    bus.guestAccess = false; // native code (firmware calls, SDK functions)
    check(!throws([&] { (void)bus.read32(0xa05f6900); }), "native code uses the bus directly");
    ib::boot::BootBus open;
    open.guestAccess = true;
    check(!throws([&] { (void)open.read32(0xa05f7480); }), "without strictContract the access goes through");
    check(open.outsideContract == 1, "and is counted");
    check(open.outside.address == 0xa05f7480 && open.outside.width == 4 && !open.outside.writing, "with its address");
    check(!throws([&] { open.serviceWrite(id(Service::Timer), 4, 0xa05f6910, 0); }), "so does a site of another service");
    check(open.outsideContract == 2 && open.outside.address == 0xa05f6910 && open.outside.writing, "counted too");
    // A null pointer of the game: the console has its boot ROM there, which answers reads and ignores writes, and goes on.
    check(!throws([&] { if (open.read32(4) || open.read16(0x8c) || open.read8(0xa0000001)) throw std::runtime_error("not zero"); }),
          "a read through a null pointer gives zero and the game goes on");
    check(!throws([&] { open.write32(4, 7); }) && open.read32(4) == 0, "a write there changes nothing");
    check(open.outsideContract == 7 && open.outside.address == 4 && !open.outside.writing, "and the log keeps them");
    check(throws([&] { (void)open.read32(2); }), "a misaligned access is still an error, as on the console");
    // The game's own exit (back to the console menu) is told apart from an unknown system call.
    const auto exits = [](uint32_t function) {
        ib::boot::BootBus b;
        ib::legacy::BootFirmware firmware;
        hh::sh4::Sh4State s;
        s.pc = 0x8c001008;
        s.r[4] = function;
        try { firmware.dispatch(s, b); } catch (const ib::legacy::ReturnToConsole&) { return 1; } catch (const std::runtime_error&) { return 2; }
        return 0;
    };
    check(exits(1) == 1 && exits(3) == 1, "the game's exit closes the game");
    check(exits(0) == 0, "the normal call returns");
    check(exits(9) == 2, "an unknown system call is an error");
    if (failures) return 1;
    std::printf("system contract ok\n");
    return 0;
}
