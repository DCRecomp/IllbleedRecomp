// SPDX-License-Identifier: MIT
#include "ib/input_axis.hpp"

using ib::native::normalizeStickAxis;

static_assert(normalizeStickAxis(0, 0) == 0);
static_assert(normalizeStickAxis(-3000, 3000) == 0);
static_assert(normalizeStickAxis(3000, 3000) == 0);
static_assert(normalizeStickAxis(3001, 3000) > 0);
static_assert(normalizeStickAxis(-3001, 3000) < 0);
static_assert(normalizeStickAxis(-32768, 3000) == -1);
static_assert(normalizeStickAxis(32767, 3000) == 1);
static_assert(normalizeStickAxis(-32768, 65535) == -1);
static_assert(normalizeStickAxis(32767, 65535) == 1);
static_assert(normalizeStickAxis(-16384, 0) == -0.5f);
static_assert(normalizeStickAxis(16883, 1000) == 0.5f - 0.5f / 31767.0f);

int main() {}
