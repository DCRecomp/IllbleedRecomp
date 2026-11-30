// SPDX-License-Identifier: MIT
// SH-4 FPU semantics shared by the step executor (src/cpu.cpp) and by the C++
// emitted by ib-sh4-aot. Moved unchanged from the executor (Head Hunter
// Recompiled reference, MIT; see LICENSE.reference) so that both paths run the
// same code. Each function executes one instruction; PR/SZ/FR/DN/RM are read
// from the state at run time because they are not known when translating.
#pragma once

#include <bit>
#include <cfenv>
#include <cmath>
#include <cstdint>

#include "sh4/bus.hpp"
#include "sh4/cpu.hpp"

// FPSCR.RM is applied with fesetround. Without FENV_ACCESS the optimizer may move
// the arithmetic outside the rounding window (seen in MSVC Release: 3 / -5.25
// rounded to nearest with RM=01). GCC needs -frounding-math (set in CMake).
#if defined(_MSC_VER) && !defined(__clang__)
#pragma fenv_access(on)
#elif defined(__clang__)
#pragma STDC FENV_ACCESS ON
#endif

namespace hh::sh4::fpu {

inline float f32(uint32_t u) { return std::bit_cast<float>(u); }
inline uint32_t u32(float f) { return std::bit_cast<uint32_t>(f); }

// Denormal flush (FPSCR.DN).
inline float dn(float v, const Sh4State& c) {
    if (!(c.fpscr & kFpscrDN)) return v;
    return std::fpclassify(v) == FP_SUBNORMAL ? (std::signbit(v) ? -0.0f : 0.0f) : v;
}
inline double dn_d(double v, const Sh4State& c) {
    if (!(c.fpscr & kFpscrDN)) return v;
    return std::fpclassify(v) == FP_SUBNORMAL ? (std::signbit(v) ? -0.0 : 0.0) : v;
}

// Rounding mode (FPSCR.RM) applied around one operation; RM=0 uses the host mode.
template <typename F>
auto with_round(const Sh4State& c, F&& fn) {
#if defined(FE_TOWARDZERO) && defined(FE_UPWARD) && defined(FE_DOWNWARD)
    const int rm = int(c.fpscr & kFpscrRM);
    if (rm == 0) return fn();
    const int saved = std::fegetround();
    std::fesetround(rm == 1 ? FE_TOWARDZERO : rm == 2 ? FE_UPWARD : FE_DOWNWARD);
    auto r = fn();
    std::fesetround(saved);
    return r;
#else
    (void)c;
    return fn();
#endif
}

// ftrc saturation (float/double -> int32, manual).
inline uint32_t ftrc_sat(double v) {
    if (std::isnan(v)) return 0x80000000u;
    if (v >= 2147483648.0) return 0x7FFFFFFFu;
    if (v < -2147483648.0) return 0x80000000u;
    return uint32_t(int32_t(v));
}

// FSCA table equivalent to the hardware table.
inline const float* fsca_table() {
    static const float* table = [] {
        auto* t = new float[0x20000];
        for (uint32_t k = 0; k < 0x10000; ++k) {
            const double ang = double(k) * (6.283185307179586476925 / 65536.0);
            t[2 * k] = float(std::sin(ang));
            t[2 * k + 1] = float(std::cos(ang));
        }
        return t;
    }();
    return table;
}

enum class Arith { add, sub, mul, div };

inline void arith(Sh4State& c, Arith op, unsigned n, unsigned m) {
    if (c.pr_bit()) {
        const double a = dn_d(c.get_dr(n), c);
        const double b = dn_d(c.get_dr(m), c);
        switch (op) {
            case Arith::add: c.set_dr(n, with_round(c, [&] { return a + b; })); break;
            case Arith::sub: c.set_dr(n, with_round(c, [&] { return a - b; })); break;
            case Arith::mul: c.set_dr(n, with_round(c, [&] { return a * b; })); break;
            case Arith::div: c.set_dr(n, with_round(c, [&] { return a / b; })); break;
        }
        c.set_dr(n, dn_d(c.get_dr(n), c)); // result flush (FTZ)
        return;
    }
    const float a = dn(f32(c.fr[n]), c);
    const float b = dn(f32(c.fr[m]), c);
    switch (op) {
        case Arith::add: c.set_fr(n, u32(with_round(c, [&] { return a + b; }))); break;
        case Arith::sub: c.set_fr(n, u32(with_round(c, [&] { return a - b; }))); break;
        case Arith::mul: c.set_fr(n, u32(with_round(c, [&] { return a * b; }))); break;
        case Arith::div: c.set_fr(n, u32(with_round(c, [&] { return a / b; }))); break;
    }
}

// Comparisons return the new T bit.
inline bool cmp_eq(const Sh4State& c, unsigned n, unsigned m) {
    if (c.pr_bit()) return dn_d(c.get_dr(n), c) == dn_d(c.get_dr(m), c);
    return f32(c.fr[n]) == f32(c.fr[m]);
}
inline bool cmp_gt(const Sh4State& c, unsigned n, unsigned m) {
    if (c.pr_bit()) return dn_d(c.get_dr(n), c) > dn_d(c.get_dr(m), c);
    return f32(c.fr[n]) > f32(c.fr[m]);
}

inline void abs(Sh4State& c, unsigned n) { c.fr[c.pr_bit() ? (n & 14u) : n] &= 0x7FFFFFFFu; }
inline void neg(Sh4State& c, unsigned n) { c.fr[c.pr_bit() ? (n & 14u) : n] ^= 0x80000000u; }

// Always single precision (PR=1 is undefined by the manual; follows the oracle).
inline void mac(Sh4State& c, unsigned n, unsigned m) {
    const float p = f32(c.fr[0]) * f32(c.fr[m]);
    c.fr[n] = u32(p + f32(c.fr[n]));
}

inline void sqrt(Sh4State& c, unsigned n) {
    if (c.pr_bit()) {
        c.set_dr(n, with_round(c, [&] { return std::sqrt(dn_d(c.get_dr(n), c)); }));
        c.set_dr(n, dn_d(c.get_dr(n), c));
        return;
    }
    c.set_fr(n, u32(with_round(c, [&] { return std::sqrt(dn(f32(c.fr[n]), c)); })));
    c.set_fr(n, u32(dn(f32(c.fr[n]), c)));
}

inline void srra(Sh4State& c, unsigned n) {
    if (c.pr_bit()) return; // undefined with PR=1: no-op
    c.set_fr(n, u32(1.0f / std::sqrt(f32(c.fr[n]))));
}

inline void ldi0(Sh4State& c, unsigned n) { c.fr[n] = 0x00000000u; }
inline void ldi1(Sh4State& c, unsigned n) { c.fr[n] = 0x3F800000u; }
inline void lds(Sh4State& c, unsigned n) { c.fpul = c.fr[n & 0xF]; }
inline void sts(Sh4State& c, unsigned n) { c.fr[n & 0xF] = c.fpul; }

inline void float_from_fpul(Sh4State& c, unsigned n) {
    if (c.pr_bit()) c.set_dr(n, double(int32_t(c.fpul)));
    else c.fr[n & 0xF] = u32(float(int32_t(c.fpul)));
}
inline void trc(Sh4State& c, unsigned n) {
    if (c.pr_bit()) c.fpul = ftrc_sat(c.get_dr(n));
    else c.fpul = ftrc_sat(double(f32(c.fr[n & 0xF])));
}
inline void cnvsd(Sh4State& c, unsigned n) { c.set_dr(n, double(f32(c.fpul))); }
inline void cnvds(Sh4State& c, unsigned n) { c.fpul = u32(float(c.get_dr(n))); }

inline void sca(Sh4State& c, unsigned n) {
    if (c.pr_bit()) return; // undefined with PR=1: no-op
    const float* t = fsca_table() + 2 * (c.fpul & 0xFFFF);
    const unsigned b = n & 14u; // DR14 for rn=15 (0xFFFD)
    c.fr[b] = u32(t[0]);
    c.fr[b + 1] = u32(t[1]);
}

// Destination vector = bits 11-10 of Rn, source vector = bits 9-8.
inline void ipr(Sh4State& c, unsigned n) {
    if (c.pr_bit()) return;
    const unsigned a = ((n >> 2) & 3) * 4u;
    const unsigned b = (n & 3) * 4u;
    float s = 0.0f;
    for (unsigned k = 0; k < 4; ++k) s += f32(c.fr[a + k]) * f32(c.fr[b + k]);
    c.fr[a + 3] = u32(dn(s, c));
}

// XMTRX is column-major: element [row][col] = xf[col*4+row].
inline void trv(Sh4State& c, unsigned n) {
    if (c.pr_bit()) return;
    const unsigned a = n & 12u;
    float v[4], res[4];
    for (unsigned k = 0; k < 4; ++k) v[k] = dn(f32(c.fr[a + k]), c);
    for (unsigned row = 0; row < 4; ++row) {
        float s = 0.0f;
        for (unsigned k = 0; k < 4; ++k) s += dn(f32(c.xf[row + 4u * k]), c) * v[k];
        res[row] = s;
    }
    for (unsigned k = 0; k < 4; ++k) c.fr[a + k] = u32(res[k]);
}

inline void rchg(Sh4State& c) { if (!c.pr_bit()) c.set_fpscr(c.fpscr ^ kFpscrFR); }
inline void schg(Sh4State& c) { if (!c.pr_bit()) c.set_fpscr(c.fpscr ^ kFpscrSZ); }

// fmov: every form looks only at SZ (spec note).
inline void mov_rr(Sh4State& c, unsigned n, unsigned m) {
    if (!c.sz_bit()) {
        c.fr[n & 0xF] = c.fr[m & 0xF];
        return;
    }
    const uint32_t* s = c.fpair(m);
    uint32_t* d = c.fpair(n);
    const uint32_t a = s[0], b = s[1];
    d[0] = a;
    d[1] = b;
}

inline void store_words(Sh4State& c, Sh4Bus& bus, uint32_t a, unsigned m) {
    if (c.sz_bit()) {
        const uint32_t* s = c.fpair(m);
        const uint32_t v0 = s[0], v1 = s[1];
        bus.write32(a, v0);
        bus.write32(a + 4, v1);
        return;
    }
    bus.write32(a, c.fr[m & 0xF]);
}
inline void load_words(Sh4State& c, Sh4Bus& bus, uint32_t a, unsigned n) {
    if (c.sz_bit()) {
        uint32_t* d = c.fpair(n);
        const uint32_t v0 = bus.read32(a);
        const uint32_t v1 = bus.read32(a + 4);
        d[0] = v0;
        d[1] = v1;
        return;
    }
    c.fr[n & 0xF] = bus.read32(a);
}

inline void mov_store(Sh4State& c, Sh4Bus& bus, unsigned n, unsigned m) { store_words(c, bus, c.r[n], m); }
inline void mov_store_idx(Sh4State& c, Sh4Bus& bus, unsigned n, unsigned m) {
    store_words(c, bus, c.r[n] + c.r[0], m);
}
inline void mov_store_pre(Sh4State& c, Sh4Bus& bus, unsigned n, unsigned m) {
    const uint32_t a = c.r[n] - (c.sz_bit() ? 8u : 4u);
    store_words(c, bus, a, m);
    c.r[n] = a;
}
inline void mov_load(Sh4State& c, Sh4Bus& bus, unsigned n, unsigned m) { load_words(c, bus, c.r[m], n); }
inline void mov_load_idx(Sh4State& c, Sh4Bus& bus, unsigned n, unsigned m) {
    load_words(c, bus, c.r[m] + c.r[0], n);
}
inline void mov_load_post(Sh4State& c, Sh4Bus& bus, unsigned n, unsigned m) {
    const uint32_t a = c.r[m];
    load_words(c, bus, a, n);
    c.r[m] = a + (c.sz_bit() ? 8u : 4u);
}

} // namespace hh::sh4::fpu

#if defined(_MSC_VER) && !defined(__clang__)
#pragma fenv_access(off)
#elif defined(__clang__)
#pragma STDC FENV_ACCESS OFF
#endif
