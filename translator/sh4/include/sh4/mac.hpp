// SPDX-License-Identifier: MIT
#pragma once
#include "sh4/cpu.hpp"
#include <algorithm>


namespace hh::sh4 {
inline void accumulate64(Sh4State& s, std::int64_t product) {
    const auto value = ((std::uint64_t{s.mach} << 32) | s.macl) + std::uint64_t(product);
    s.mach = std::uint32_t(value >> 32);
    s.macl = std::uint32_t(value);
}
inline void macLong(Sh4State& s, Sh4Bus& bus, unsigned n, unsigned m) {
    const auto lhs = std::int32_t(bus.read32(s.r[n]));
    s.r[n] += 4;
    const auto rhs = std::int32_t(bus.read32(s.r[m]));
    s.r[m] += 4;
    const auto product = std::int64_t{lhs} * rhs;
    if (!(s.sr & kSrS)) { accumulate64(s, product); return; }
    constexpr auto limit = std::int64_t{1} << 47;
    const auto acc = std::int64_t{std::int16_t(s.mach)} * (std::int64_t{1} << 32) + s.macl;
    const auto result = std::clamp(acc + product, -limit, limit - 1);
    s.mach = (s.mach & 0xffff0000u) | (std::uint32_t(std::uint64_t(result) >> 32) & 0xffffu);
    s.macl = std::uint32_t(result);
}
inline void macWord(Sh4State& s, Sh4Bus& bus, unsigned n, unsigned m) {
    const auto lhs = std::int16_t(bus.read16(s.r[n]));
    s.r[n] += 2;
    const auto rhs = std::int16_t(bus.read16(s.r[m]));
    s.r[m] += 2;
    const auto product = std::int64_t{lhs} * rhs;
    if (!(s.sr & kSrS)) { accumulate64(s, product); return; }
    const auto sum = std::int32_t(s.macl) + product;
    const auto result = std::clamp<std::int64_t>(sum, INT32_MIN, INT32_MAX);
    if (sum != result) s.mach |= 1u;
    s.macl = std::uint32_t(result);
}
}
