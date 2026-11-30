// Source: Head Hunter Recompiled, translator/sh4/src/cpu.cpp (MIT; see LICENSE.reference).
// SPDX-License-Identifier: MIT
#include "sh4/cpu.hpp"

#include <cstring>
#include <utility>

namespace hh::sh4 {

void Sh4State::reset(uint32_t entry) {
    // Guarda os hooks do host; o resto volta ao estado de reset.
    void (*trapa)(Sh4State&, uint32_t) = on_trapa;
    void (*ldtlb)(Sh4State&) = on_ldtlb;
    void (*cache)(Sh4State&, uint32_t, uint32_t) = on_cache;
    void (*sleep)(Sh4State&) = on_sleep;
    void (*illegal)(Sh4State&, uint32_t, uint16_t) = on_illegal;
    *this = Sh4State{};
    pc = entry;
    on_trapa = trapa;
    on_ldtlb = ldtlb;
    on_cache = cache;
    on_sleep = sleep;
    on_illegal = illegal;
}

// Bancos de R0-R7: banco efetivo 1 so em modo privilegiado com RB=1
// (modelo da referencia MIT, coerente com o manual: os registradores
// Rn_BANK sao o banco NAO selecionado por RB).
void Sh4State::set_sr(uint32_t v) {
    v &= kSrWritable;
    const bool b1_old = (sr & kSrMD) && (sr & kSrRB);
    const bool b1_new = (v & kSrMD) && (v & kSrRB);
    if (b1_old != b1_new) {
        for (int i = 0; i < 8; ++i) std::swap(r[i], rbank[i]);
    }
    sr = v;
}

void Sh4State::set_fpscr(uint32_t v) {
    v &= kFpscrWritable;
    if (((v ^ fpscr) & kFpscrFR) != 0) {
        uint32_t tmp[16];
        std::memcpy(tmp, fr, sizeof(tmp));
        std::memcpy(fr, xf, sizeof(tmp));
        std::memcpy(xf, tmp, sizeof(tmp));
    }
    fpscr = v;
}

} // namespace hh::sh4
