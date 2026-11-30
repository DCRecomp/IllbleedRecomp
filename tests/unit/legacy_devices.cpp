// SPDX-License-Identifier: MIT
// Synthetic checks for the IB05 hybrid-boot providers. No game data.
#include "legacy/aica/aica.hpp"
#include "legacy/aica/arm7.hpp"
#include "legacy/boot/boot_bus.hpp"
#include "legacy/firmware/disc_boot.hpp"
#include "legacy/pvr/pvr_render.hpp"
#include "legacy/pvr/pvr_ta.hpp"

#include <bit>
#include <cstring>
#include <iostream>
#include <map>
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

int main() {
    testArm();
    testAica();
    testTaAndRender();
    testMapleAndG2();
    testFlash();
    testYuvConverter();
    testTextureTargetAndFog();
    if (failures) return 1;
    std::cout << "legacy devices ok\n";
}
