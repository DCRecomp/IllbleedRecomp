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

#if defined(__x86_64__) && defined(__GNUC__)
#include <xmmintrin.h>
#define IB_FPU_X64_ASM 1
#elif defined(_M_X64) && defined(_MSC_VER)
#include <emmintrin.h>
#define IB_FPU_X64_MSVC 1
#endif

namespace hh::sh4::fpu {

inline float f32(uint32_t u) { return std::bit_cast<float>(u); }
inline uint32_t u32(float f) { return std::bit_cast<uint32_t>(f); }

// Denormal flush (FPSCR.DN): a zero exponent leaves only the sign.
inline float dn(float v, const Sh4State& c) {
    const uint32_t u = u32(v);
    if (!(c.fpscr & kFpscrDN) || (u & 0x7F800000u)) return v;
    return f32(u & 0x80000000u);
}
inline double dn_d(double v, const Sh4State& c) {
    const uint64_t u = std::bit_cast<uint64_t>(v);
    if (!(c.fpscr & kFpscrDN) || (u & 0x7FF0000000000000ull)) return v;
    return std::bit_cast<double>(u & 0x8000000000000000ull);
}

enum class Arith { add, sub, mul, div };

// One operation in the mode of FPSCR.RM; RM=0 uses the host mode. The optimizer
// must not move the arithmetic outside the rounding window (seen in MSVC Release:
// 3 / -5.25 rounded to nearest with RM=01), and the window costs as much as the
// operation, so on x86-64 it is two MXCSR loads instead of two fesetround calls,
// which also reload the x87 control word that no operation here uses.
// The thread runs with the default MXCSR (nothing here changes it), so the control
// words are constants: reading it back first would cost more than the operation.
#if defined(IB_FPU_X64_ASM) || defined(IB_FPU_X64_MSVC)
inline constexpr unsigned kMxcsr[4] = {0x1F80, 0x7F80, 0x5F80, 0x3F80}; // near, 0, +inf, -inf
#endif
#if defined(IB_FPU_X64_ASM)
// One asm statement: mode, operation and restore cannot be separated.
#define IB_FPU_ROUNDED(insn, type)                                                            \
    {                                                                                         \
        type r = a;                                                                           \
        __asm__ __volatile__("ldmxcsr %[mode]\n\t" insn " %[b], %[r]\n\tldmxcsr %[host]"      \
                             : [r] "+x"(r) : [b] "x"(b), [mode] "m"(kMxcsr[rm]), [host] "m"(kMxcsr[0])); \
        return r;                                                                             \
    }
inline float rounded(Arith op, float a, float b, unsigned rm) {
    switch (op) {
        case Arith::add: if (!rm) return a + b; IB_FPU_ROUNDED("addss", float)
        case Arith::sub: if (!rm) return a - b; IB_FPU_ROUNDED("subss", float)
        case Arith::mul: if (!rm) return a * b; IB_FPU_ROUNDED("mulss", float)
        default: if (!rm) return a / b; IB_FPU_ROUNDED("divss", float)
    }
}
inline double rounded(Arith op, double a, double b, unsigned rm) {
    switch (op) {
        case Arith::add: if (!rm) return a + b; IB_FPU_ROUNDED("addsd", double)
        case Arith::sub: if (!rm) return a - b; IB_FPU_ROUNDED("subsd", double)
        case Arith::mul: if (!rm) return a * b; IB_FPU_ROUNDED("mulsd", double)
        default: if (!rm) return a / b; IB_FPU_ROUNDED("divsd", double)
    }
}
inline float rounded_sqrt(float b, unsigned rm) { const float a = b; if (!rm) return std::sqrt(b); IB_FPU_ROUNDED("sqrtss", float) }
inline double rounded_sqrt(double b, unsigned rm) { const double a = b; if (!rm) return std::sqrt(b); IB_FPU_ROUNDED("sqrtsd", double) }
#undef IB_FPU_ROUNDED
#else
#if defined(_MSC_VER) && !defined(__clang__)
#pragma fenv_access(on)
#elif defined(__clang__)
#pragma STDC FENV_ACCESS ON
#endif // GCC needs -frounding-math (set in CMake).
template <typename F>
auto in_mode(unsigned rm, F&& fn) {
    if (rm == 0) return fn();
#if defined(IB_FPU_X64_MSVC)
    _mm_setcsr(kMxcsr[rm]);
    auto r = fn();
    _mm_setcsr(kMxcsr[0]);
    return r;
#elif defined(FE_TOWARDZERO) && defined(FE_UPWARD) && defined(FE_DOWNWARD)
    const int saved = std::fegetround();
    std::fesetround(rm == 1 ? FE_TOWARDZERO : rm == 2 ? FE_UPWARD : FE_DOWNWARD);
    auto r = fn();
    std::fesetround(saved);
    return r;
#else
    return fn();
#endif
}
template <typename T>
T rounded(Arith op, T a, T b, unsigned rm) {
    switch (op) {
        case Arith::add: return in_mode(rm, [&] { return a + b; });
        case Arith::sub: return in_mode(rm, [&] { return a - b; });
        case Arith::mul: return in_mode(rm, [&] { return a * b; });
        default: return in_mode(rm, [&] { return a / b; });
    }
}
template <typename T>
T rounded_sqrt(T v, unsigned rm) { return in_mode(rm, [&] { return std::sqrt(v); }); }
#if defined(_MSC_VER) && !defined(__clang__)
#pragma fenv_access(off)
#elif defined(__clang__)
#pragma STDC FENV_ACCESS OFF
#endif
#endif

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

inline void arith(Sh4State& c, Arith op, unsigned n, unsigned m) {
    const unsigned rm = c.fpscr & kFpscrRM;
    if (c.pr_bit()) {
        // The result is flushed too (FTZ).
        c.set_dr(n, dn_d(rounded(op, dn_d(c.get_dr(n), c), dn_d(c.get_dr(m), c), rm), c));
        return;
    }
    c.set_fr(n, u32(rounded(op, dn(f32(c.fr[n]), c), dn(f32(c.fr[m]), c), rm)));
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
    const unsigned rm = c.fpscr & kFpscrRM;
    if (c.pr_bit()) {
        c.set_dr(n, dn_d(rounded_sqrt(dn_d(c.get_dr(n), c), rm), c));
        return;
    }
    c.set_fr(n, u32(dn(rounded_sqrt(dn(f32(c.fr[n]), c), rm), c)));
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
        bus.store32(a, v0);
        bus.store32(a + 4, v1);
        return;
    }
    bus.store32(a, c.fr[m & 0xF]);
}
inline void load_words(Sh4State& c, Sh4Bus& bus, uint32_t a, unsigned n) {
    if (c.sz_bit()) {
        uint32_t* d = c.fpair(n);
        const uint32_t v0 = bus.load32(a);
        const uint32_t v1 = bus.load32(a + 4);
        d[0] = v0;
        d[1] = v1;
        return;
    }
    c.fr[n & 0xF] = bus.load32(a);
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

#undef IB_FPU_X64_ASM
#undef IB_FPU_X64_MSVC
