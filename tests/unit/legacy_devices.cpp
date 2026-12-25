// SPDX-License-Identifier: MIT
// Synthetic checks for the IB05 hybrid-boot providers. No game data.
#include "system/aica/aica.hpp"
#include "system/aica/arm7.hpp"
#include "system/bus/boot_bus.hpp"
#include "system/firmware/disc_boot.hpp"
#include "system/pvr/pvr_render.hpp"
#include "system/pvr/pvr_ta.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; }
}

class Memory final : public ib::aica::ArmBus {
public:
    std::vector<uint8_t> bytes = std::vector<uint8_t>(0x4000);
    uint32_t read32(uint32_t a) override { uint32_t v; std::memcpy(&v, &bytes[a & 0x3ffc], 4); return v; }
    uint16_t read16(uint32_t a) override { uint16_t v; std::memcpy(&v, &bytes[a & 0x3ffe], 2); return v; }
    uint8_t read8(uint32_t a) override { return bytes[a & 0x3fff]; }
    void write32(uint32_t a, uint32_t v) override { std::memcpy(&bytes[a & 0x3ffc], &v, 4); }
    void write16(uint32_t a, uint16_t v) override { std::memcpy(&bytes[a & 0x3ffe], &v, 2); }
    void write8(uint32_t a, uint8_t v) override { bytes[a & 0x3fff] = v; }
    void put(uint32_t a, std::initializer_list<uint32_t> words) { for (auto w : words) { write32(a, w); a += 4; } }
};

void testArm() {
    Memory m;
    m.put(0x00, {0xEA0003FE});                         // b 0x1000
    m.put(0x1c, {0xE3A08077, 0xE25EF004});             // fiq: mov r8,#0x77 ; subs pc,lr,#4
    m.put(0x1000, {
        0xE321F013,             // msr cpsr_c,#0x13 (SVC, IRQ and FIQ enabled)
        0xE3A00005, 0xE3A01007, // mov r0,#5 ; mov r1,#7
        0xE0020190,             // mul r2,r0,r1
        0xE0823101,             // add r3,r2,r1,lsl #2
        0xE253403F,             // subs r4,r3,#63
        0x03A05001, 0x13A05002, // moveq r5,#1 ; movne r5,#2
        0xE3A06C01,             // mov r6,#0x100
        0xE5863004,             // str r3,[r6,#4]
        0xE5D67004,             // ldrb r7,[r6,#4]
        0xE8A6000F,             // stmia r6!,{r0-r3}
        0xE9360F00,             // ldmdb r6!,{r8-r11}
        0xEB000000,             // bl 0x103c
        0xEAFFFFFE,             // 0x1038: b .
        0xE3A0C009, 0xE1A0F00E  // 0x103c: mov r12,#9 ; mov pc,lr
    });
    ib::aica::Arm7 cpu(m);
    cpu.reset();
    for (int i = 0; i < 40 && cpu.pc() != 0x1038; ++i) cpu.step();
    check(cpu.pc() == 0x1038, "arm program reaches the idle loop");
    check(cpu.r(2) == 35 && cpu.r(3) == 63, "arm multiply and shifted add");
    check(cpu.r(5) == 1, "arm condition after subs");
    check(cpu.r(7) == 63, "arm byte load after store");
    check(cpu.r(8) == 5 && cpu.r(11) == 63 && cpu.r(6) == 0x100, "arm block transfer and write-back");
    check(cpu.r(12) == 9 && cpu.r(14) == 0x1038, "arm branch with link and return");
    cpu.step();
    check(cpu.pc() == 0x1038, "arm idle branch");
    cpu.setFiq(true);
    cpu.step();
    check(cpu.pc() == 0x1c && (cpu.cpsr() & 0x1f) == 0x11, "arm fiq entry");
    cpu.setFiq(false);
    cpu.step();
    check(cpu.r(8) == 0x77, "arm banked fiq register");
    cpu.step();
    check(cpu.pc() == 0x1038 && (cpu.cpsr() & 0x1f) == 0x13 && cpu.r(8) == 5, "arm fiq return restores mode and bank");
}

// Words and bytes may use the sound RAM directly; the reference reaches the same RAM
// only through the bus.
void testArmDirectRam() {
    const std::vector<std::vector<uint32_t>> programs = {
        // Waits for a flag in RAM with a call inside the loop, as a sound driver does.
        {0xE3A00C02, 0xE5901000, 0xE3510000, 0xEB000002, 0x0AFFFFFB, 0xE2822001, 0xEAFFFFF9, 0xE1A0F00E},
        // A counter in a register and one in memory.
        {0xE3A00C02, 0xE2833001, 0xEAFFFFFD},
        {0xE3A00C02, 0xE5903004, 0xE2833001, 0xE5803004, 0xEAFFFFFB},
        // Byte and halfword traffic with a turn of 256 iterations, then a self branch.
        {0xE3A00C02, 0xE3A03C01, 0xE5D04005, 0xE1D050B6, 0xE2533001, 0x1AFFFFFB, 0xEAFFFFFE},
        // A counter stored as a byte and as a halfword, and read back.
        {0xE3A00C02, 0xE2833001, 0xE5C03005, 0xE5D04005, 0xE1C030B6, 0xEAFFFFFA},
        // Two counters that repeat after 12 turns.
        {0xE3A00C02, 0xE3A03003, 0xE2533001, 0x03A03003, 0xE2544001, 0x43A04003, 0xEAFFFFFA},
    };
    for (size_t p = 0; p < programs.size(); ++p) {
        Memory slow;
        uint32_t at = 0;
        for (const uint32_t word : programs[p]) { slow.write32(at, word); at += 4; }
        Memory other = slow; // the same RAM behind the bus (halfwords) and the pointer
        auto& ram = other.bytes;
        ib::aica::Arm7 reference(slow), fast(other, ram.data(), uint32_t(ram.size()));
        reference.reset();
        fast.reset();
        int a = 0, b = 0;
        bool same = true;
        for (int sample = 0; sample < 400 && same; ++sample) {
            if (sample % 37 == 36) { // the SH-4 sets or clears the flag between samples
                const uint32_t flag = sample % 2;
                slow.write32(0x200, flag);
                std::memcpy(&ram[0x200], &flag, 4);
            }
            a += 512;
            b += 512;
            while (a > 0) a -= int(reference.step());
            while (b > 0) b -= int(fast.step());
            same = a == b && reference.pc() == fast.pc() && reference.cpsr() == fast.cpsr() &&
                   reference.instructions == fast.instructions && ram == slow.bytes;
            for (unsigned r = 0; r < 15; ++r) same = same && reference.r(r) == fast.r(r);
        }
        check(same, ("arm with direct RAM equals the bus, program " + std::to_string(p)).c_str());
    }
}

void testAica() {
    std::vector<uint8_t> ram(2u << 20);
    ib::aica::Aica aica(ram);
    aica.writeRegister(0x2890, 4, 0x00fe);   // timer A, count 0xfe, one sample per step
    aica.writeRegister(0x28b4, 4, 0x0040);   // MCIEB: timer A to the SH-4
    aica.run(4535);
    check(!(aica.readRegister(0x28b8, 4) & 0x40), "aica timer A before overflow");
    aica.run(4535);
    check(aica.readRegister(0x28b8, 4) & 0x40, "aica timer A overflow sets MCIPD");
    check(aica.mainInterrupt(), "aica main interrupt line");
    aica.writeRegister(0x28bc, 4, 0x40);
    check(!aica.mainInterrupt(), "aica MCIRE clears the main interrupt");
    check(aica.readRegister(0x2890, 4) == 0x0000, "aica timer wraps to zero");
    // Release the sound CPU on a loop in sound RAM.
    const uint32_t loop = 0xEAFFFFFE;
    std::memcpy(ram.data(), &loop, 4);
    aica.writeRegister(0x2c00, 4, 0x0301);
    aica.writeRegister(0x2c00, 4, 0x0300);
    aica.run(4535 * 4);
    check(aica.cpu().instructions > 0 && aica.cpu().pc() == 0, "aica sound CPU runs after reset release");
}

struct Regs {
    std::map<uint32_t, uint32_t> values;
    uint32_t operator()(uint32_t a) const { auto it = values.find(a); return it == values.end() ? 0 : it->second; }
};
uint32_t fbits(float f) { return std::bit_cast<uint32_t>(f); }
void put32(std::vector<uint8_t>& vram, uint32_t o, uint32_t v) { std::memcpy(&vram[o], &v, 4); }
uint16_t get16(const std::vector<uint8_t>& vram, uint32_t o) { uint16_t v; std::memcpy(&v, &vram[o], 2); return v; }

void testTaAndRender() {
    ib::pvr::TaDecoder ta;
    ta.init();
    // Opaque polygon, packed colour, Gouraud, depth mode "always", no culling.
    const uint32_t pcw = (4u << 29) | (0u << 24) | 2u;
    const uint32_t global[8] = {pcw, 7u << 29, 0x20800000u, 0, 0, 0, 0, 0};
    check(ta.write(global) == 0, "ta global parameter");
    auto vertex = [&](float x, float y, bool end) {
        const uint32_t v[8] = {(7u << 29) | (end ? 1u << 28 : 0), fbits(x), fbits(y), fbits(1.f), 0, 0, 0xffff0000u, 0};
        return ta.write(v);
    };
    vertex(0, 0, false); vertex(64, 0, false); vertex(0, 64, true);
    const uint32_t end[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    check(ta.write(end) == (1u << 7), "ta opaque list end interrupt");
    // Sprite: list type translucent, three corners and D computed on the plane.
    const uint32_t sprite[8] = {(5u << 29) | (2u << 24), 0, 0, 0, 0xff00ff00u, 0, 0, 0};
    ta.write(sprite);
    const uint32_t s1[8] = {7u << 29, fbits(100), fbits(100), fbits(2), fbits(120), fbits(100), fbits(2), fbits(120)};
    const uint32_t s2[8] = {fbits(120), fbits(2), fbits(100), fbits(120), 0, 0, 0, 0};
    ta.write(s1);
    ta.write(s2);
    const auto list = ta.take();
    check(list.strips.size() == 2 && list.strips[0].vertices.size() == 3, "ta polygon strip");
    check(list.strips[1].vertices.size() == 4 && list.strips[1].vertices[2].z == 2.f &&
          list.strips[1].vertices[3].x == 120.f, "ta sprite corners");

    std::vector<uint8_t> vram(8u << 20);
    // Background plane at PARAM_BASE + 0x1000: ISP, TSP, TCW and three packed vertices (blue).
    put32(vram, 0x1000, 0); put32(vram, 0x1004, 0x20800000u); put32(vram, 0x1008, 0);
    for (int i = 0; i < 3; ++i) {
        const uint32_t o = 0x100c + 16 * i; // x, y, z and one skipped word (colour)
        put32(vram, o, 0); put32(vram, o + 4, 0); put32(vram, o + 8, fbits(0.5f)); put32(vram, o + 12, 0xff0000ffu);
    }
    Regs r;
    r.values = {{0x005f808c, 0x400u | (1u << 24)}, {0x005f8088, fbits(0.0001f)}, {0x005f8048, 1}, {0x005f804c, 160},
                {0x005f8060, 0x200000}, {0x005f8068, 639u << 16}, {0x005f806c, 479u << 16},
                {0x005f813c, 19u | (14u << 16)}, {0x005f8098, 1}};
    ib::pvr::DisplayList opaque;
    opaque.strips.push_back(list.strips[0]);
    const auto stats = ib::pvr::render(opaque, std::cref(r), vram);
    check(stats.width == 640 && stats.height == 480 && stats.triangles == 3, "render size and triangles");
    check(get16(vram, 0x200000 + (10 * 640 + 10) * 2) == 0xf800, "render triangle in RGB565");
    check(get16(vram, 0x200000 + (400 * 640 + 600) * 2) == 0x001f, "render background plane");
    // IB13: the command list of the same frame, and the fallback when a backend cannot run.
    const auto commands = ib::pvr::buildRenderList(opaque, std::cref(r), vram);
    // Background (two triangles) and the triangle share one state, so they merge into one draw.
    check(commands.draws.size() == 1 && commands.draws[0].count == 9 && commands.vertices.size() == 9 &&
          commands.frame.width == 640 && commands.draws[0].state.depthMode == 7 && !commands.draws[0].state.blend,
          "command list: background and triangle");
    struct Failing final : ib::native::render::Backend {
        const char* name() const override { return "failing"; }
        bool render(const ib::native::render::RenderList&, std::vector<uint32_t>&) override { return false; }
    } failing;
    std::vector<uint8_t> vram2 = vram;
    std::fill(vram2.begin() + 0x200000, vram2.begin() + 0x200000 + 640 * 480 * 2, uint8_t(0));
    const auto fallback = ib::pvr::render(opaque, std::cref(r), vram2, &failing);
    check(fallback.fallbacks == 1 && std::string(fallback.backend) == "software" && vram2 == vram,
          "failing backend falls back to the software model");
    r.values[0x005f8044] = 1u | (1u << 2) | (1u << 23);
    r.values[0x005f805c] = 319u | (479u << 10) | (1u << 20);
    r.values[0x005f8050] = 0x200000;
    std::vector<uint32_t> rgba;
    int w = 0, h = 0;
    check(ib::pvr::readFramebuffer(std::cref(r), vram, false, rgba, w, h) && w == 640 && h == 480,
          "framebuffer readout size");
    check(rgba.size() == 640u * 480 && rgba[10 * 640 + 10] == 0xff0000f8u && rgba[400 * 640 + 600] == 0xfff80000u,
          "framebuffer readout colours");
}

// 16-bit frames have a direct loop for rows inside VRAM and a byte loop for frames that
// wrap around its end: both must give the same image, which has pixels worked out by hand.
void testFramebufferFormats() {
    constexpr uint32_t width = 640, height = 32, mask = (8u << 20) - 1;
    std::vector<uint32_t> pixels(width * height);
    for (uint32_t i = 0; i < pixels.size(); ++i) pixels[i] = i * 0x9E3779B1u;
    pixels[0] = 0x80C46A35u;           // A=80 B=C4 G=6A R=35
    pixels[1] = 0x7FFF07F8u;           // A=7F B=FF G=07 R=F8
    const uint16_t expected[4][2] = {  // KRGB1555 with K set, RGB565, ARGB4444, ARGB1555 with threshold 80
        {0x99B8, 0xFC1F}, {0x3358, 0xF83F}, {0x836C, 0x7F0F}, {0x99B8, 0x7C1F}};
    ib::pvr::RenderStats stats;
    stats.width = width;
    stats.height = height;
    for (uint32_t mode = 0; mode < 4; ++mode) {
        const std::string name = "framebuffer format " + std::to_string(mode);
        std::vector<uint8_t> frames[2];
        std::vector<uint32_t> shown[2];
        const uint32_t bases[2] = {0x100000, mask + 1 - 1280 * 5 - 6}; // the second one wraps inside a row
        for (int i = 0; i < 2; ++i) {
            std::vector<uint8_t> vram(mask + 1);
            Regs r;
            r.values = {{0x005f8048, mode | 0x8000u | (0x80u << 16)}, {0x005f804c, 160}, {0x005f8060, bases[i]},
                        {0x005f8068, (width - 1) << 16}, {0x005f806c, (height - 1) << 16},
                        {0x005f8044, 1u | ((mode == 1) << 2) | (5u << 4) | (1u << 23)},
                        {0x005f805c, (width / 2 - 1) | ((height - 1) << 10) | (1u << 20)}, {0x005f8050, bases[i]}};
            ib::pvr::writeFrame(std::cref(r), vram, pixels, stats);
            for (uint32_t at = 0; at < width * height * 2; ++at) frames[i].push_back(vram[(bases[i] + at) & mask]);
            check(size_t(std::count(vram.begin(), vram.end(), 0)) >= vram.size() - width * height * 2,
                  (name + " stays inside the frame").c_str());
            int w = 0, h = 0;
            check(ib::pvr::readFramebuffer(std::cref(r), vram, false, shown[i], w, h) && w == int(width) && h == int(height),
                  (name + " readout size").c_str());
        }
        check(get16(frames[0], 0) == expected[mode][0] && get16(frames[0], 2) == expected[mode][1], (name + " by hand").c_str());
        check(frames[0] == frames[1], (name + " written across the end of VRAM").c_str());
        check(shown[0] == shown[1], (name + " read across the end of VRAM").c_str());
        // 5 is added below each channel: R=6 G=D B=18 in 1555, R=6 G=1A B=18 in 565.
        if (mode == 0) check(shown[0][0] == 0xFFC56D35u, "framebuffer readout 1555 by hand");
        if (mode == 1) check(shown[0][0] == 0xFFC56935u, "framebuffer readout 565 by hand");
    }
}

// The render in the background reads a copy of VRAM that only takes the changed pages.
// The reference bus renders at once, from VRAM itself.
void testBackgroundVram() {
    auto now = std::make_unique<ib::boot::BootBus>(), later = std::make_unique<ib::boot::BootBus>();
    later->asyncRender = true;
    const auto both = [&](uint32_t a, uint32_t v) { now->write32(a, v); later->write32(a, v); };
    // Background plane at PARAM_BASE + 0x1000; its colour is the picture.
    both(0xa5001000, 0); both(0xa5001004, 0x20800000u); both(0xa5001008, 0);
    for (uint32_t i = 0; i < 3; ++i) { both(0xa500100c + 16 * i, 0); both(0xa5001010 + 16 * i, 0); both(0xa5001014 + 16 * i, fbits(0.5f)); }
    both(0xa05f808c, 0x400u | (1u << 24)); both(0xa05f8088, fbits(0.0001f));
    both(0xa05f8048, 1); both(0xa05f804c, 160);
    both(0xa05f8068, 639u << 16); both(0xa05f806c, 479u << 16);
    both(0xa05f813c, 19u | (14u << 16)); both(0xa05f8098, 1);
    // The plane is written by the CPU, except in the last frame: its parameters are the red
    // picture of the frame before (0xf800f800 in every word, so the colour is green 0xf8).
    const struct { uint32_t plane, target, colour; } frames[] = {
        {0xa5001000, 0x200000, 0xff0000ff}, {0xa5001000, 0x200000, 0xffffffff},
        {0xa5001000, 0x400000, 0xff0000ff}, {0xa5001000, 0x200000, 0xffff0000}, {0, 0x400000, 0}};
    for (const auto& f : frames) {
        if (f.plane) for (uint32_t i = 0; i < 3; ++i) both(f.plane + 0x18 + 16 * i, f.colour);
        else both(0xa05f8020, 0x200000); // PARAM_BASE
        both(0xa05f8060, f.target);
        both(0xa05f8014, 1); // STARTRENDER
        later->finishRender();
        check(now->vram == later->vram, "background render equals the immediate one");
    }
    const uint32_t middle = 0x400000 + (200 * 640 + 300) * 2;
    check(get16(later->vram, middle) == 62u << 5, "background render reads a picture it has just drawn");
    both(0xa05f8020, 0);
    for (uint32_t i = 0; i < 3; ++i) both(0xa5001018 + 16 * i, 0xffffffffu);

    // A triangle sent by the store queues in one bus and word by word in the other. The first
    // unit is cut in two: its beginning is already in the FIFO when the queue sends the rest.
    const std::vector<std::array<uint32_t, 8>> units = {
        {(4u << 29) | 2u, 7u << 29, 0x20800000u, 0, 0, 0, 0, 0},
        {7u << 29, fbits(0), fbits(0), fbits(1), 0, 0, 0xffff0000u, 0},
        {7u << 29, fbits(640), fbits(0), fbits(1), 0, 0, 0xffff0000u, 0},
        {(7u << 29) | (1u << 28), fbits(0), fbits(480), fbits(1), 0, 0, 0xffff0000u, 0},
        {0, 0, 0, 0, 0, 0, 0, 0}};
    std::vector<uint32_t> words(units.size() * 8);
    std::memcpy(words.data(), units.data(), words.size() * 4);
    both(0xa05f8144, 0x80000000u); // TA_LIST_INIT
    later->write32(0xff000038, 0x10);
    for (unsigned lead : {8u, 4u}) { // whole units, then units across the FIFO boundary
        both(0xa05f6900, 0xffffffffu);
        both(0xa05f8144, 0x80000000u);
        for (const uint32_t w : words) now->write32(0xb0000000, w);
        size_t at = lead & 7;
        for (size_t i = 0; i < at; ++i) later->write32(0xb0000000, words[i]);
        for (; at + 8 <= words.size(); at += 8) {
            for (uint32_t i = 0; i < 8; ++i) later->write32(0xe0000000 + 4 * i, words[at + i]);
            later->prefetch(0xe0000000);
        }
        for (; at < words.size(); ++at) later->write32(0xb0000000, words[at]);
        check((now->read32(0xa05f6900) & (1u << 7)) && now->read32(0xa05f6900) == later->read32(0xa05f6900),
              "store queue ends the opaque list");
        both(0xa05f8060, 0x200000);
        both(0xa05f8014, 1);
        later->finishRender();
        check(now->vram == later->vram && get16(later->vram, 0x200000 + (10 * 640 + 10) * 2) == 0xf800,
              "store queue triangle equals the word by word one");
        both(0xa05f8060, 0x400000); // an empty frame, so the next triangle has to be drawn again
        both(0xa05f8014, 1);
        later->finishRender();
    }
}

void testMapleAndG2() {
    ib::boot::BootBus bus;
    hh::sh4::Sh4State cpu;
    cpu.set_sr(cpu.sr | hh::sh4::kSrBL);
    // Two frames: device request to port A (controller) and to port B (empty).
    bus.write32(0xac001000, 0x00000000);                 // port A, one word
    bus.write32(0xac001004, 0x0c002000);
    bus.write32(0xac001008, 0x00002001);                 // device request, recipient 0x20
    bus.write32(0xac00100c, 0x80010000);                 // last, port B
    bus.write32(0xac001010, 0x0c002100);
    bus.write32(0xac001014, 0x00002001);
    bus.write32(0xa05f6c04, 0x0c001000);
    bus.write32(0xa05f6c14, 1);
    bus.write32(0xa05f6c18, 1);
    for (int i = 0; i < 2000 && (bus.read32(0xa05f6c18) & 1); ++i) bus.tick(cpu, 1000);
    check(!(bus.read32(0xa05f6c18) & 1) && (bus.read32(0xa05f6900) & (1u << 12)), "maple DMA completes with interrupt");
    check(bus.read32(0xac002000) == (5u | (0x20u << 16) | (28u << 24)) && bus.read32(0xac002004) == 0x01000000u,
          "maple controller device status");
    check(bus.read32(0xac002100) == 0xffffffffu, "maple empty port");
    // G2 channel 0: 32 bytes from system RAM to sound RAM.
    for (uint32_t i = 0; i < 8; ++i) bus.write32(0xac003000 + 4 * i, 0x11111111u * (i + 1));
    bus.write32(0xa05f7800, 0x00800100);
    bus.write32(0xa05f7804, 0x0c003000);
    bus.write32(0xa05f7808, 0x80000020);
    bus.write32(0xa05f780c, 0);
    bus.write32(0xa05f7814, 1);
    bus.write32(0xa05f7818, 1);
    check(bus.read32(0xa0800100) == 0x11111111u && bus.read32(0xa080011c) == 0x88888888u, "g2 DMA copies to sound RAM");
    check((bus.read32(0xa05f6900) & (1u << 15)) && bus.read32(0xa05f7814) == 0, "g2 DMA end interrupt and auto-disable");
}

// Time only recomputes the devices when something can happen. A bus that recomputes
// them at every tick (a control register write does that) is the reference.
void testCalmTicks() {
    struct Side {
        ib::boot::BootBus bus;
        hh::sh4::Sh4State cpu;
        std::vector<ib::boot::BootBus::TraceEntry> trace;
    };
    auto calm = std::make_unique<Side>(), busy = std::make_unique<Side>();
    for (Side* s : {calm.get(), busy.get()}) {
        s->cpu.reset(0x8c010000);
        s->bus.trace = &s->trace;
        s->bus.write16(0xffd00004, 0x7531);    // IPRA: a different level for each timer
        s->bus.write32(0xa05f6930, 0x001fffff); // IML6NRM: every Holly event at level 6
        s->bus.write32(0xffd80008, 999);        // TCOR0, TCNT0: underflow every 1000 ticks of 16 cycles
        s->bus.write32(0xffd8000c, 999);
        s->bus.write16(0xffd80010, 0x0020);     // TCR0: UNIE, peripheral clock / 4
        s->bus.write8(0xffd80004, 1);           // TSTR: start channel 0
    }
    // The interrupts are masked in SR, so the underflow shows in TCR0 only.
    uint64_t cycle = 0;
    calm->cpu.sr = busy->cpu.sr = hh::sh4::kSrMD | 0xf0u;
    while (cycle + 20 < 16000) { calm->bus.tick(calm->cpu, 20); cycle += 20; }
    check(!(calm->bus.read16(0xffd80010) & 0x100), "timer before its underflow");
    calm->bus.tick(calm->cpu, 20);
    check((calm->bus.read16(0xffd80010) & 0x100) && calm->bus.read32(0xffd8000c) == 999, "timer underflow at 16000 cycles");
    for (uint64_t c = 0; c < 16000; c += 20) busy->bus.tick(busy->cpu, 20);

    // A register written after the next event was computed counts from that write on.
    auto late = std::make_unique<Side>();
    late->cpu.reset(0x8c010000);
    late->cpu.set_sr(hh::sh4::kSrMD);
    late->bus.write16(0xffd00004, 0x0500);     // IPRA: level 5 for channel 1
    late->bus.write16(0xffd8001c, 0x0020);     // TCR1: UNIE
    late->bus.write32(0xffd80018, 99);         // TCNT1: 1600 cycles
    for (int i = 0; i < 50; ++i) late->bus.tick(late->cpu, 20);
    late->bus.write8(0xffd80004, 2);           // TSTR: start channel 1
    for (int i = 0; i < 79; ++i) late->bus.tick(late->cpu, 20);
    check(late->cpu.pc == 0x8c010000, "no interrupt before the timer started late underflows");
    late->bus.tick(late->cpu, 20);
    check(late->cpu.pc == late->cpu.vbr + 0x600 && late->bus.read32(0xff000028) == 0x420,
          "interrupt of a timer started late, at its cycle");

    uint32_t seed = 0x1234567;
    const auto next = [&seed](uint32_t n) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) % n; };
    bool same = true;
    uint64_t taken = 0;
    for (uint32_t i = 0; i < 400000 && same; ++i) {
        const uint32_t action = next(600), value = next(4096), channel = next(3);
        const bool open = next(4) != 0;
        for (Side* s : {calm.get(), busy.get()}) {
            auto& bus = s->bus;
            if (action == 0) bus.write32(0xffd80008 + 12 * channel, value);
            else if (action == 1) bus.write32(0xffd8000c + 12 * channel, value);
            else if (action == 2) bus.write16(0xffd80010 + 12 * channel, uint16_t((value & 3) | (value & 0x20)));
            else if (action == 3) bus.write8(0xffd80004, uint8_t(value & 7));
            else if (action == 4) bus.write16(0xffd00004, uint16_t(value * 16));
            else if (action == 5) bus.write32(0xa05f80cc, (value % 262) | ((value * 7) % 262) << 16);
            else if (action == 6) bus.write32(0xa05f6900, 0xffffffff);      // acknowledge
            else if (action == 7) bus.write32(0xa05f6930, value << 3);
            else if (action < 40 && open && s->cpu.pc == s->cpu.vbr + 0x600) { // the handler returns
                s->cpu.set_sr(s->cpu.ssr);
                s->cpu.pc = s->cpu.spc;
            } else if (action == 41) s->cpu.set_sr(hh::sh4::kSrMD | (value & 0xf0u));
            if (s == busy.get()) bus.write32(0xff000020, 0); // TRA: no effect on the devices
            const uint32_t before = s->cpu.pc;
            s->bus.tick(s->cpu, 20);
            if (s == calm.get() && s->cpu.pc != before) ++taken;
        }
        same = calm->cpu.pc == busy->cpu.pc && calm->cpu.sr == busy->cpu.sr && calm->bus.fields == busy->bus.fields;
        if (i % 64 == 0) {
            for (uint32_t c = 0; c < 3; ++c)
                same = same && calm->bus.read32(0xffd8000c + 12 * c) == busy->bus.read32(0xffd8000c + 12 * c) &&
                       calm->bus.read16(0xffd80010 + 12 * c) == busy->bus.read16(0xffd80010 + 12 * c);
            same = same && calm->bus.read32(0xa05f6900) == busy->bus.read32(0xa05f6900) &&
                   calm->bus.read32(0xff000028) == busy->bus.read32(0xff000028); // INTEVT
        }
    }
    check(same, "calm ticks equal recomputing at every tick");
    check(taken > 20 && calm->bus.fields >= 2, "the comparison took interrupts and crossed fields");
    check(!calm->trace.empty() && calm->trace == busy->trace, "the same Holly events at the same cycles");
}

// load/store reach main RAM directly; every other address must act as readN/writeN.
void testDirectRam() {
    ib::boot::BootBus bus;
    bool same = true;
    uint32_t value = 0x01020304;
    for (const uint32_t base : {0x0c000000u, 0x8c000000u, 0xac000000u, 0x0dfffff0u, 0x8f000000u, 0x04001000u, 0xa5001000u, 0x00801000u}) {
        bus.store32(base + 4, value);
        same = same && bus.read32(base + 4) == value && bus.load32(base + 4) == value;
        bus.write32(base + 8, ~value);
        same = same && bus.load32(base + 8) == ~value && bus.load16(base + 10) == uint16_t(~value >> 16) &&
               bus.load8(base + 9) == uint8_t(~value >> 8);
        bus.store16(base + 6, 0xbeef);
        bus.store8(base + 4, 0x5a);
        same = same && bus.read16(base + 6) == 0xbeef && bus.read8(base + 4) == 0x5a &&
               bus.read32(base + 4) == (0xbeef0000u | (value & 0xff00u) | 0x5au);
        value = value * 3 + 1;
    }
    check(same, "direct RAM equals the bus");
    bus.write32(0x0c000100, 0x11223344);
    check(bus.load32(0x8d000100) == 0x11223344 && bus.load32(0xaf000100) == 0x11223344, "direct RAM mirrors");
    const auto refuses = [](auto access) {
        try { access(); } catch (const std::exception&) { return true; }
        return false;
    };
    check(refuses([&] { bus.load32(0x8c000102); }) && refuses([&] { bus.store16(0x8c000101, 0); }), "misaligned RAM is refused");
    check(refuses([&] { bus.load32(0xec000100); }), "P4 does not reach RAM");
}

void testFlash() {
    auto flash = ib::legacy::makeDefaultFlash(0x12345678, 0x1122334455667788ull);
    check(std::memcmp(&flash[0x1a000], "00110Dreamcast  ", 16) == 0 && flash[0x1a056] == 0x88, "flash factory partition");
    std::array<uint8_t, 64> block;
    check(ib::legacy::readFlashBlock(flash, 0x1c000, 0x4000, 5, block) && block[2] == 0x78 && block[5] == 0x12 &&
          block[7] == 1 && block[9] == 1, "flash system settings block");
    ib::legacy::stampSettings(flash, 0x0badf00d);
    check(ib::legacy::readFlashBlock(flash, 0x1c000, 0x4000, 5, block) && block[2] == 0x0d && block[5] == 0x0b,
          "flash clock stamp rewrites the block with a valid CRC");
    flash[0x1c000 + 64 + 10] ^= 1; // corrupt the payload: CRC no longer matches
    check(!ib::legacy::readFlashBlock(flash, 0x1c000, 0x4000, 5, block), "flash block with a bad CRC is ignored");
}

void testYuvConverter() {
    ib::boot::BootBus bus;
    bus.write32(0xa05f8148, 0x00100000);         // TA_YUV_TEX_BASE
    bus.write32(0xa05f814c, 0);                  // one 16x16 macroblock, 4:2:0
    for (uint32_t i = 0; i < 384; i += 4) {
        uint32_t word = 0;
        for (uint32_t b = 0; b < 4; ++b) {
            const uint32_t at = i + b;           // U (0-63), V (64-127), Y (128-383)
            const uint8_t v = at < 64 ? 0x40 : at < 128 ? 0xc0 : uint8_t(at - 128);
            word |= uint32_t(v) << (8 * b);
        }
        bus.write32(0x10800000, word);
    }
    check(bus.read32(0xa05f8150) == 1 && (bus.read32(0xa05f6900) & (1u << 6)), "yuv macroblock count and interrupt");
    // First texel pair through the 64-bit path: U, Y0, V, Y1.
    check(bus.read8(0xa4100000) == 0x40 && bus.read8(0xa4100001) == 0x00 && bus.read8(0xa4100002) == 0xc0 &&
          bus.read8(0xa4100003) == 0x01, "yuv texel layout");
}

void testTextureTargetAndFog() {
    ib::pvr::DisplayList list;
    ib::pvr::Strip s;
    s.list = 0;
    s.isp = (7u << 29) | (1u << 23);
    s.tsp = 0x20000000u; // table fog (mode 0)
    for (auto [x, y] : {std::pair{0.f, 0.f}, {64.f, 0.f}, {0.f, 64.f}}) {
        ib::pvr::Vertex v;
        v.x = x; v.y = y; v.z = 1.f; v.base = 0xff000000u;
        s.vertices.push_back(v);
    }
    list.strips.push_back(s);
    std::vector<uint8_t> vram(8u << 20);
    Regs r;
    r.values = {{0x005f808c, 0x400u | (1u << 24)}, {0x005f8088, fbits(0.0001f)}, {0x005f8048, 1}, {0x005f804c, 4},
                {0x005f8060, 0x01100000}, {0x005f8068, 31u << 16}, {0x005f806c, 31u << 16},
                {0x005f813c, 0}, {0x005f8098, 1}, {0x005f80b0, 0x00ff8000}, {0x005f80b8, 0x8000}};
    for (uint32_t i = 0; i < 128; ++i) r.values[0x005f8200 + 4 * i] = 0xffff; // full fog everywhere
    ib::pvr::render(list, std::cref(r), vram);
    // Texture target: RGB565 texel (0,0) at 0x100000 through the 64-bit path (first 4 bytes map linearly).
    uint16_t texel;
    std::memcpy(&texel, &vram[0x100000 / 2], 2);
    check(texel == ((31u << 11) | (32u << 5)), "render to texture with table fog colour");
}
}

// The translucent surfaces are ordered by what they have inside the picture: a piece of ground that passes behind the camera
// has a corner nearer than the status bars, far outside the picture, and must stay behind them (IB16, the stages).
void testTranslucentOrder() {
    std::vector<uint8_t> vram(8u << 20);
    put32(vram, 0x1000, 0); put32(vram, 0x1004, 0x20800000u);
    Regs r;
    r.values = {{0x005f808c, 0x400u | (1u << 24)}, {0x005f8088, fbits(0.0001f)}, {0x005f8048, 1}, {0x005f804c, 160},
                {0x005f8060, 0x200000}, {0x005f8068, 639u << 16}, {0x005f806c, 479u << 16}, {0x005f813c, 19u | (14u << 16)}};
    constexpr uint32_t kBar = 0xff00ff00u, kGround = 0xffff0000u;
    const auto strip = [](uint32_t colour, std::initializer_list<std::array<float, 3>> corners) {
        ib::pvr::Strip s;
        s.list = 2;
        s.isp = (4u << 29) | (1u << 26); // greater, no depth write
        s.tsp = 0x20800000u;
        for (const auto& c : corners) {
            ib::pvr::Vertex v;
            v.x = c[0]; v.y = c[1]; v.z = c[2]; v.base = colour;
            s.vertices.push_back(v);
        }
        return s;
    };
    const auto last = [&](const ib::pvr::DisplayList& l) { // the colour drawn last
        const auto commands = ib::pvr::buildRenderList(l, std::cref(r), vram);
        return commands.vertices.back().base;
    };
    const auto bar = strip(kBar, {{100, 420, .9f}, {500, 420, .9f}, {100, 440, .9f}});
    ib::pvr::DisplayList l;
    l.strips = {bar, strip(kGround, {{77.7f, 336.4f, .0196f}, {7902.7f, 18277.6f, 1.f}, {1317.6f, 504.9f, .0288f}})};
    check(last(l) == kBar, "ground past the camera stays behind the bars");
    l.strips[1] = strip(kGround, {{100, 300, .95f}, {300, 300, .95f}, {100, 470, .95f}});
    check(last(l) == kGround, "a surface nearer inside the picture is drawn over");
    l.strips[1] = strip(kGround, {{-400, 430, .1f}, {1040, 430, 1.9f}, {-400, 470, .1f}});
    check(last(l) == kGround, "the depth at the picture's edge counts");
    l.strips = {strip(kGround, {{700, 0, 5.f}, {900, 0, 5.f}, {700, 90, 5.f}}), bar};
    check(last(l) == kBar, "a surface outside the picture does not count");
    r.values[0x005f8098] = 1; // the game asks for its own order
    l.strips = {bar, strip(kGround, {{100, 300, .1f}, {300, 300, .1f}, {100, 470, .1f}})};
    check(last(l) == kGround, "without the automatic order the list's order is kept");
}

int main() {
    testArm();
    testArmDirectRam();
    testAica();
    testTaAndRender();
    testFramebufferFormats();
    testBackgroundVram();
    testMapleAndG2();
    testCalmTicks();
    testDirectRam();
    testFlash();
    testYuvConverter();
    testTextureTargetAndFog();
    testTranslucentOrder();
    if (failures) return 1;
    std::cout << "legacy devices ok\n";
}
