// IB04: runs a synthetic SH-4 program through the C++ emitted by ib-sh4-aot and
// through the IB03 step executor, then compares the whole CPU state and memory.
// Programs live in tests/unit/sh4_aot_*_program.txt and hold no game data.
#include "sh4/aot_runtime.hpp"
#include "sh4/cpu.hpp"

#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>

void run(hh::sh4::Sh4State& s, hh::sh4::Sh4Bus& bus);
#ifdef IB_CALLEE
void callee(hh::sh4::Sh4State& s, hh::sh4::Sh4Bus& bus);
#endif

namespace {

constexpr std::uint32_t kBase = 0x1000;
#ifdef IB_ENTRY
constexpr std::uint32_t kEntry = IB_ENTRY;
#else
constexpr std::uint32_t kEntry = kBase;
#endif
constexpr std::uint16_t kProgram[] = {IB_PROGRAM};
constexpr std::uint32_t kCount = sizeof(kProgram) / sizeof(kProgram[0]);
constexpr std::uint32_t kCalleeBase = 0x1800;
constexpr std::uint32_t kSavedStack = 0x1234FEDCu;
#ifdef IB_CALLEE
constexpr std::uint16_t kCallee[] = {IB_CALLEE};
// The main program returns with rts/jmp to this address, which holds no code.
constexpr std::uint32_t kEnd = 0xFF00;
#else
constexpr std::uint32_t kEnd = kBase + 2u * kCount;
#endif

int dispatches = 0;

class FlatBus final : public hh::sh4::Sh4Bus {
public:
    std::array<std::uint8_t, 1u << 16> mem{};

    std::uint8_t read8(std::uint32_t a) override { return mem[a & 0xFFFF]; }
    std::uint16_t read16(std::uint32_t a) override {
        return static_cast<std::uint16_t>(read8(a) | read8(a + 1) << 8);
    }
    std::uint32_t read32(std::uint32_t a) override {
        return static_cast<std::uint32_t>(read16(a)) | static_cast<std::uint32_t>(read16(a + 2)) << 16;
    }
    void write8(std::uint32_t a, std::uint8_t v) override { mem[a & 0xFFFF] = v; }
    void write16(std::uint32_t a, std::uint16_t v) override {
        write8(a, static_cast<std::uint8_t>(v));
        write8(a + 1, static_cast<std::uint8_t>(v >> 8));
    }
    void write32(std::uint32_t a, std::uint32_t v) override {
        write16(a, static_cast<std::uint16_t>(v));
        write16(a + 2, static_cast<std::uint16_t>(v >> 16));
    }
};

void prepare(FlatBus& bus) {
    for (std::uint32_t i = 0; i < kCount; ++i) bus.write16(kBase + 2 * i, kProgram[i]);
#ifdef IB_CALLEE
    for (std::uint32_t i = 0; i < sizeof(kCallee) / sizeof(kCallee[0]); ++i)
        bus.write16(kCalleeBase + 2 * i, kCallee[i]);
#endif
    bus.write32(0x1128, 0x12345678u);              // literal for mov.l @(disp,PC)
    bus.write16(0x1148, 0x8001u);                  // literal for mov.w @(disp,PC), sign-extended
    bus.write32(0x3000, std::bit_cast<std::uint32_t>(1.5f));
    bus.write32(0x3004, std::bit_cast<std::uint32_t>(-2.25f));
    bus.write32(0x3008, std::bit_cast<std::uint32_t>(3.0f));
}

void prepare(hh::sh4::Sh4State& state) {
    state.reset(kEntry);
    state.pr = kEnd;
    state.sgr = kSavedStack;
#ifdef IB_CALLEE
    state.on_cache = [](hh::sh4::Sh4State& cpu, std::uint32_t, std::uint32_t) {
        cpu.gbr = cpu.pc;
    };
#endif
}

int failures = 0;

void compare(const char* name, std::uint32_t translated, std::uint32_t reference) {
    if (translated == reference) return;
    std::printf("FALHA: %s traduzido=%08X executor=%08X\n", name, unsigned(translated), unsigned(reference));
    ++failures;
}

void compareBank(const char* bank, const std::uint32_t* translated, const std::uint32_t* reference,
                 unsigned count) {
    char name[16];
    for (unsigned i = 0; i < count; ++i) {
        std::snprintf(name, sizeof(name), "%s%u", bank, i);
        compare(name, translated[i], reference[i]);
    }
}

} // namespace

// Host side of the AOT contract: the only translated callee lives at kCalleeBase.
void hh::sh4::aot::dispatch(Sh4State& s, Sh4Bus& bus, std::uint32_t target) {
    ++dispatches;
    compare("pc no despacho", s.pc, target);
#ifdef IB_CALLEE
    if (target == kCalleeBase) {
        callee(s, bus);
        return;
    }
#endif
    (void)bus;
    std::printf("FALHA: despacho para endereco sem codigo traduzido %08X\n", unsigned(target));
    ++failures;
    s.pc = kEnd;
}

void hh::sh4::aot::return_mismatch(Sh4State& s, Sh4Bus&, std::uint32_t expected) {
    std::printf("FALHA: retorno para %08X, esperado %08X\n", unsigned(s.pc), unsigned(expected));
    ++failures;
}

int main() {
    auto referenceBus = std::make_unique<FlatBus>();
    auto translatedBus = std::make_unique<FlatBus>();
    prepare(*referenceBus);
    prepare(*translatedBus);

    const bool trace = std::getenv("IB_TRACE") != nullptr;
    auto reference = std::make_unique<hh::sh4::Sh4State>();
    prepare(*reference);
    for (int steps = 0; reference->pc != kEnd; ++steps) {
        const auto pc = reference->pc;
        const auto result = reference->step(*referenceBus);
        if (trace) {
            const auto* row = hh::sh4::lookup(result.opcode);
            std::printf("%04X %04X %s\n", unsigned(pc), unsigned(result.opcode), row ? row->mnemonic : "?");
        }
        if (steps > 1000 || result.illegal) {
            std::printf("FALHA: o executor nao chegou ao fim do programa\n");
            return 1;
        }
    }

    auto translated = std::make_unique<hh::sh4::Sh4State>();
    prepare(*translated);
    run(*translated, *translatedBus);

    compare("pc", translated->pc, reference->pc);
    compareBank("r", translated->r, reference->r, 16);
    compareBank("rbank", translated->rbank, reference->rbank, 8);
    compareBank("fr", translated->fr, reference->fr, 16);
    compareBank("xf", translated->xf, reference->xf, 16);
    compare("sr", translated->sr, reference->sr);
    compare("fpscr", translated->fpscr, reference->fpscr);
    compare("fpul", translated->fpul, reference->fpul);
    compare("pr", translated->pr, reference->pr);
    compare("mach", translated->mach, reference->mach);
    compare("macl", translated->macl, reference->macl);
    compare("gbr", translated->gbr, reference->gbr);
    compare("vbr", translated->vbr, reference->vbr);
    compare("ssr", translated->ssr, reference->ssr);
    compare("spc", translated->spc, reference->spc);
    compare("sgr", translated->sgr, reference->sgr);
    compare("dbr", translated->dbr, reference->dbr);
    for (std::uint32_t a = 0; a < referenceBus->mem.size(); ++a) {
        if (referenceBus->mem[a] != translatedBus->mem[a]) {
            std::printf("FALHA: memoria %04X traduzido=%02X executor=%02X\n", unsigned(a),
                        unsigned(translatedBus->mem[a]), unsigned(referenceBus->mem[a]));
            ++failures;
        }
    }

    // Spot checks derived by hand, so a shared mistake in both paths is still caught.
#if IB_CASE == 1
    if (translated->r[3] != 0xFFFFFF80u || translated->r[9] != 0x12345678u ||
        translated->r[10] != 0xFFFF8001u) {
        std::printf("FALHA: extensao de sinal ou literal PC-relativo inesperado\n");
        ++failures;
    }
    if (translated->r[5] != 0xFFFFFFC0u || translated->r[6] != 0xFFFFC010u ||
        translated->r[7] != 0x40400000u) {
        std::printf("FALHA: carga com origem e destino no mesmo registrador\n");
        ++failures;
    }
#elif IB_CASE == 2
    // fcmp/gt -5.25 > -2.25 is false, fcmp/eq is true, ftrc(2.25 * 1.0) = 2, and
    // PR=2 travels through the stack into MACH. r8 carries the bits of 3 / -5.25
    // (flds into FPUL, then float/ftrc in double, which is exact): with the reset
    // FPSCR (RM=01, toward zero) the fraction 0x124924.92... truncates to 0xBF124924.
    if (translated->r[2] != 0 || translated->r[3] != 1 || translated->r[4] != 2 ||
        translated->r[8] != 0xBF124924u || translated->mach != 2) {
        std::printf("FALHA: resultado de ponto flutuante inesperado r2=%X r3=%X r4=%X r8=%X mach=%X\n",
                    unsigned(translated->r[2]), unsigned(translated->r[3]), unsigned(translated->r[4]),
                    unsigned(translated->r[8]), unsigned(translated->mach));
        ++failures;
    }
#elif IB_CASE == 3
    // callee returns r4 + r5 + 1: bsr (3+5), jsr (7+5), bsrf (11+5) and the tail jmp (9+5);
    // four dispatches, and the tail jump returns straight to the sentinel.
    if (translated->r[6] != 9 || translated->r[7] != 13 || translated->r[8] != 17 ||
        translated->r[0] != 15 || translated->pr != kEnd || dispatches != 4) {
        std::printf("FALHA: chamadas r0=%u r6=%u r7=%u r8=%u pr=%X despachos=%d\n", unsigned(translated->r[0]),
                    unsigned(translated->r[6]), unsigned(translated->r[7]), unsigned(translated->r[8]),
                    unsigned(translated->pr), dispatches);
        ++failures;
    }
    compare("pc visto pelo hook PREF", translated->gbr, kCalleeBase + 4);
#elif IB_CASE == 4
    // Derived by hand: rotl 0xFFFFFFF8 with T=0 gives 0xFFFFFFF1 and rotr 0x1FFFFFFC
    // with T=1 gives 0x0FFFFFFE (rotation without T); ldc/stc R0_BANK carry r1;
    // GBR stores leave 7E 00 7E 00 at 0x3004 and and/or/xor.b leave 0x7F at 0x3008.
    if (translated->r[4] != 0xFFFFFFF1u || translated->r[1] != 0x0FFFFFFEu ||
        translated->r[14] != 0x0FFFFFFEu || translatedBus->read32(0x3004) != 0x007E007Eu ||
        translatedBus->read8(0x3008) != 0x7Fu) {
        std::printf("FALHA: ALU r1=%08X r4=%08X r14=%08X m3004=%08X m3008=%02X\n", unsigned(translated->r[1]),
                    unsigned(translated->r[4]), unsigned(translated->r[14]),
                    unsigned(translatedBus->read32(0x3004)), unsigned(translatedBus->read8(0x3008)));
        ++failures;
    }
    if (translated->r[11] != 1 || translated->r[12] != kSavedStack ||
        translated->r[13] != kSavedStack || translatedBus->read32(0x5C) != kSavedStack ||
        translatedBus->read32(0x58) != kSavedStack) {
        std::printf("FALHA: transferencias SGR/DBR ou SR restaurado por RTE\n");
        ++failures;
    }
    compare("resultado dos lacos BF e BF/S", translated->r[10], 12);
#elif IB_CASE == 5
    compare("resultado do salto local final e retorno", translated->r[0], 7);
    compare("resultado gravado pela funcao", translatedBus->read32(0x3000), 17);
    compare("registrador que mudou depois de fixado o destino", translated->r[7], 0x1024);
    compare("caminho condicional ignorado", translated->r[10], 0);
    compare("despachos externos", dispatches, 0);
#elif IB_CASE == 6
    compare("resultado das duas transferencias por literal", translated->r[0], 12);
    compare("alvo latched antes de substituir r1 no slot", translated->r[1], 3);
    compare("destino do salto encadeado", translated->r[2], 0x1028);
    compare("despachos externos", dispatches, 0);
#elif IB_CASE == 7
    // Four grayscale pixels in row-major order, stored as a 2x2 image.
    compare("pixels da imagem de teste", translatedBus->read32(0x30), 0x44332211u);
#endif
    if (failures == 0) std::printf("ok: %u instrucoes; estado da CPU e 64 KiB de memoria coincidem\n", kCount);
    return failures == 0 ? 0 : 1;
}
